#ifndef DATASPEC_INCLUDE_H
#define DATASPEC_INCLUDE_H

#include <pthread.h>
#include <stdatomic.h>
#include <libssh/libssh.h>
/* module datathread : donnees specifiques */

/* donnees specifiques */
typedef struct DataSpec_t {
  pthread_t id;               /* identifiant du thread */
  atomic_bool termine;        /* vrai quand le thread n'a plus rien a faire */
  ssh_session session;
  int id_client;
} DataSpec;

#endif
