#ifndef NAVWEBTEL_INCLUDE_H
#define NAVWEBTEL_INCLUDE_H

#include <stdatomic.h>
#include <libssh/libssh.h>

#define TAILLE_MOT_CLEF 32
#define TAILLE_CHEMIN 64
#define NB_COMMANDES_MAX 16

struct nwt_commande
{
	char mot_clef[TAILLE_MOT_CLEF];
	char cible[TAILLE_CHEMIN];
};

struct nwt_page
{
	char contenu[16384];
	size_t longueur;
	struct nwt_commande commandes[NB_COMMANDES_MAX];
	int nb_commandes;
};

// Dialogue avec le client jusqu'à ce qu'il quitte, que la connexion soit perdue,
// que *arret devienne vrai ou que rien ne soit tapé pendant inactivite_s secondes
void navwebtel(ssh_channel canal, int id_client, atomic_bool* arret, int inactivite_s);

#endif
