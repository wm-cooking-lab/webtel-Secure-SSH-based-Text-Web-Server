#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "navwebtel.h"
#include "journal.h"

#define PAGE_ACCUEIL "index.nwt"
#define ATTENTE_LECTURE_MS 500

static const char* const échappement_titres[] =
{
	"",
	"    \033[1;4;36m",
	"        \033[1;4m",
	"            \033[4m",
	"                \033[3m"
};

// Ajoute du texte à la page, en le tronquant si elle est pleine
__attribute__((format(printf, 2, 3)))
static void nwt_ajouter(struct nwt_page* page, const char* format, ...)
{
	size_t reste = sizeof page->contenu - page->longueur;
	va_list args;
	va_start(args, format);
	int n = vsnprintf(page->contenu + page->longueur, reste, format, args);
	va_end(args);
	if (n < 0) return;
	page->longueur += ((size_t)n < reste) ? (size_t)n : reste - 1;
}

static void nwt_ajouter_titre(struct nwt_page* page, const char* ligne)
{
	size_t niveau = strspn(ligne, "#");
	const char* titre = ligne + niveau;
	if (niveau > 4) niveau = 4; // Le niveau maximal est 4
	nwt_ajouter(page, "%s%s\033[0m\r\n", échappement_titres[niveau], titre);
}

// Une ligne vaut par exemple "f fichier.nwt", ou " fichier.nwt" pour la commande vide
static void nwt_extraire_commande(struct nwt_page* page, const char* ligne)
{
	if (page->nb_commandes >= NB_COMMANDES_MAX) return;
	struct nwt_commande* commande = &page->commandes[page->nb_commandes];
	commande->mot_clef[0] = '\0';

	int valide = (ligne[0] == ' ')
		? sscanf(ligne, " %63s", commande->cible) == 1
		: sscanf(ligne, "%31s %63s", commande->mot_clef, commande->cible) == 2;
	if (valide) page->nb_commandes++;
}

static void nwt_extraire_page(struct nwt_page* page, const char* chemin_fichier)
{
	static const char tirets[] = "---------------------------------";
	page->contenu[0] = '\0';
	page->longueur = 0;
	page->nb_commandes = 0;
	nwt_ajouter(page, "\r\n%s%s%s\r\n\r\n", tirets, chemin_fichier, tirets);

	char chemin[TAILLE_CHEMIN + sizeof "nwt/"];
	snprintf(chemin, sizeof chemin, "nwt/%s", chemin_fichier);
	FILE* fichier = fopen(chemin, "r");
	if (fichier == NULL)
	{
		perror(chemin);
		nwt_ajouter(page, "Page introuvable. Tapez H pour retourner à l'accueil.\r\n");
		return;
	}

	char ligne[256];
	while (fgets(ligne, sizeof ligne, fichier) != NULL)
	{
		ligne[strcspn(ligne, "\r\n")] = '\0';
		switch (ligne[0])
		{
			case '#': // Titre Markdown
				nwt_ajouter_titre(page, ligne);
				break;
			case '/': // Ligne de commentaire
				break;
			case ':': // Commande nwt
				nwt_extraire_commande(page, &ligne[1]);
				break;
			default: // Texte de la page
				nwt_ajouter(page, "%s\r\n", ligne);
		}
	}
	fclose(fichier);
}

static int ecrire(ssh_channel canal, const char* texte, size_t taille)
{
	return ssh_channel_write(canal, texte, (uint32_t)taille) == (int)taille ? 0 : -1;
}

static long long millisecondes(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t); // insensible aux changements d'heure
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

// Lit un caractère. Retourne -1 si la connexion est perdue, si le serveur s'arrête
// ou si le client ne tape rien pendant inactivite_s secondes
static int lire_caractere(ssh_channel canal, char* c, atomic_bool* arret, int inactivite_s)
{
	static const char inactif[] = "\r\nDéconnexion pour inactivité.\r\n";
	long long debut = millisecondes();
	while (!atomic_load(arret))
	{
		if (millisecondes() - debut >= inactivite_s * 1000LL)
		{
			ecrire(canal, inactif, sizeof inactif - 1);
			return -1;
		}
		int n = ssh_channel_read_timeout(canal, c, 1, 0, ATTENTE_LECTURE_MS);
		if (n == 1) return 0;
		if (n == SSH_ERROR || ssh_channel_is_eof(canal) || !ssh_channel_is_open(canal)) return -1;
	}
	return -1;
}

// Lit une ligne validée par Entrée. Les caractères en trop sont ignorés.
// Retourne -1 si la session doit se terminer
static int lire_ligne(ssh_channel canal, char* ligne, size_t taille, atomic_bool* arret, int inactivite_s)
{
	size_t longueur = 0;
	char c;
	while (lire_caractere(canal, &c, arret, inactivite_s) == 0)
	{
		if (c == '\r' || c == '\n')
		{
			ligne[longueur] = '\0';
			return ecrire(canal, "\r\n", 2);
		}
		if (c == 3 || c == 4) // CTRL-C ou CTRL-D
		{
			return -1;
		}
		if (c == 127 || c == '\b') // Retour arrière
		{
			if (longueur == 0) continue;
			// Un caractère accentué occupe plusieurs octets en UTF-8
			while (longueur > 1 && ((unsigned char)ligne[longueur - 1] & 0xC0) == 0x80) longueur--;
			longueur--;
			if (ecrire(canal, "\b \b", 3) < 0) return -1;
		}
		else if ((unsigned char)c >= 32 && longueur + 1 < taille)
		{
			ligne[longueur++] = c;
			if (ecrire(canal, &c, 1) < 0) return -1; // écho
		}
	}
	return -1;
}

// Retourne la page associée à la commande, ou NULL si la commande est inconnue
static const char* chercher_cible(const struct nwt_page* page, const char* requête)
{
	for (int i = 0; i < page->nb_commandes; i++)
	{
		if (strcmp(page->commandes[i].mot_clef, requête) == 0) return page->commandes[i].cible;
	}
	return strcmp(requête, "H") == 0 ? PAGE_ACCUEIL : NULL;
}

void navwebtel(ssh_channel canal, int id_client, atomic_bool* arret, int inactivite_s)
{
	static const char adieu[] = "Déconnexion.\r\n";
	static const char inconnue[] = "Commande inconnue.\r\n";
	char page_courante[TAILLE_CHEMIN] = PAGE_ACCUEIL;
	struct nwt_page page;

	while (1)
	{
		nwt_extraire_page(&page, page_courante);
		journaliser(JOURNAL_PAGE, id_client, page_courante);
		printf("%d> PAGE %s\n", id_client, page_courante);
		if (ecrire(canal, page.contenu, page.longueur) < 0) return;

		const char* cible = NULL;
		while (cible == NULL)
		{
			char requête[64];
			if (lire_ligne(canal, requête, sizeof requête, arret, inactivite_s) < 0) return;
			journaliser(JOURNAL_COMMANDE, id_client, requête);
			printf("%d> COMMANDE %s\n", id_client, requête);
			if (strcmp(requête, "Q") == 0)
			{
				ecrire(canal, adieu, sizeof adieu - 1);
				return;
			}
			cible = chercher_cible(&page, requête);
			if (cible == NULL && ecrire(canal, inconnue, sizeof inconnue - 1) < 0) return;
		}
		snprintf(page_courante, sizeof page_courante, "%s", cible);
	}
}
