#ifndef JOURNAL_INCLUDE_H
#define JOURNAL_INCLUDE_H

enum type_journal
{
	JOURNAL_COMMANDE,
	JOURNAL_PAGE
};

void journaliser_connexion(int id_client, const char* utilisateur, const char* bannière, const char* ip);
void journaliser(enum type_journal tj, int id_client, const char* action);

#endif
