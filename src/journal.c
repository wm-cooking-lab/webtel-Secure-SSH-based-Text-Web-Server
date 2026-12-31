#include <time.h>
#include <pthread.h>
#include <stdio.h>

#include "journal.h"

static pthread_mutex_t lock_connexions = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lock_commandes = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lock_pages = PTHREAD_MUTEX_INITIALIZER;

static void horodater(char* hd, size_t taille)
{
	time_t ts = time(NULL);
	struct tm horodatage;
	localtime_r(&ts, &horodatage);
	if (strftime(hd, taille, "\"%Y-%m-%d\",\"%H:%M:%S\",\"%Z\"", &horodatage) == 0)
	{
		hd[0] = '\0';
	}
}

// Écrit un champ CSV fourni par le client : les guillemets sont doublés et les
// caractères de contrôle remplacés, pour qu'il ne puisse pas falsifier le journal
static void ecrire_champ(FILE* fichier, const char* texte)
{
	fputs(",\"", fichier);
	for (; texte != NULL && *texte != '\0'; texte++)
	{
		unsigned char c = (unsigned char)*texte;
		if (c == '"') fputs("\"\"", fichier);
		else fputc((c < 32 || c == 127) ? '?' : c, fichier);
	}
	fputc('"', fichier);
}

static void ajouter_ligne(const char* journal, pthread_mutex_t* verrou, int id_client, const char* champs[], int nb_champs)
{
	char hd[64];
	horodater(hd, sizeof hd);

	pthread_mutex_lock(verrou);
	FILE* fichier = fopen(journal, "a");
	if (fichier == NULL)
	{
		perror(journal);
	}
	else
	{
		fprintf(fichier, "\"%d\",%s", id_client, hd);
		for (int i = 0; i < nb_champs; i++) ecrire_champ(fichier, champs[i]);
		fputc('\n', fichier);
		fclose(fichier);
	}
	pthread_mutex_unlock(verrou);
}

void journaliser_connexion(int id_client, const char* utilisateur, const char* bannière, const char* ip)
{
	const char* champs[] = { ip, utilisateur, bannière };
	ajouter_ligne("connexions.csv", &lock_connexions, id_client, champs, 3);
}

void journaliser(enum type_journal tj, int id_client, const char* action)
{
	if (tj == JOURNAL_COMMANDE) ajouter_ligne("commandes.csv", &lock_commandes, id_client, &action, 1);
	else ajouter_ligne("pages.csv", &lock_pages, id_client, &action, 1);
}
