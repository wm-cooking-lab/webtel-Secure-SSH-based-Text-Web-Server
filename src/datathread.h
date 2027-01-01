#ifndef DATATHREAD_INCLUDE_H
#define DATATHREAD_INCLUDE_H

/* module datathread : gestion des identites et des donnees specifiques
   des threads crees dynamiquement.
   Seul le thread principal doit appeler ces fonctions.
*/

#include <stdbool.h>

/* donnees specifiques */
#include "dataspec.h"

/* donnees dynamiques */
typedef struct DataThread_t {
  DataSpec spec;              /* donnees specifiques : voir dataspec.h */
  struct DataThread_t *next;  /* si thread suivant, alors son adresse, 
                                 sinon NULL */
} DataThread;

/*
  ajoute un element DataThread alloue avec malloc() dans la liste et
  le retourne (ou NULL si erreur).
*/
DataThread *ajouterDataThread(void);

/*
  retire de la liste et libere un element dont le thread n'a pas pu demarrer.
*/
void retirerDataThread(DataThread *element);

/*
  appelle pthread_join() sur les threads, puis les retire de la liste.
  si tous vaut false, seuls les threads deja termines sont concernes et
  la fonction ne bloque pas. sinon, elle attend la fin de tous les threads.
*/
void joinDataThread(bool tous);

/*
  retourne le nombre de threads de la liste.
*/
int compterDataThread(void);

#endif
