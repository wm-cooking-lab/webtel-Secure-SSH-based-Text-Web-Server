/* Module de gestion des donnees statiques des threads
   Voir documentation dans "datathread.h"
   (c) P Lalevée
   Modifié pour Webtel : les threads terminés sont retirés de la liste. */

#include <stdlib.h>
#include <pthread.h>

#include "datathread.h"

static DataThread *listeDataThread;

DataThread *ajouterDataThread(void) {
  DataThread *tmp = calloc(1, sizeof(DataThread));
  if (tmp == NULL) return NULL;
  atomic_init(&tmp->spec.termine, false);
  tmp->next = listeDataThread;
  listeDataThread = tmp;
  return tmp;
}

void retirerDataThread(DataThread *element) {
  DataThread **lien = &listeDataThread;
  while (*lien != NULL && *lien != element) lien = &(*lien)->next;
  if (*lien == NULL) return;
  *lien = element->next;
  free(element);
}

void joinDataThread(bool tous) {
  DataThread **lien = &listeDataThread;
  while (*lien != NULL) {
    DataThread *cur = *lien;
    if (tous || atomic_load(&cur->spec.termine)) {
      pthread_join(cur->spec.id, NULL);
      *lien = cur->next;
      free(cur);
    }
    else {
      lien = &cur->next;
    }
  }
}

int compterDataThread(void) {
  int nombre = 0;
  for (DataThread *cur = listeDataThread; cur != NULL; cur = cur->next) nombre++;
  return nombre;
}
