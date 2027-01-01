#include <stdio.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <netdb.h>
#include <sys/socket.h>
#include <libssh/libssh.h>
#include <libssh/server.h>

#include "datathread.h"
#include "navwebtel.h"
#include "journal.h"

#define ATTENTE_CLIENT_MS 500
#define DELAI_CONNEXION_S 10 // temps laissé au client pour chaque étape de la connexion

// Réglages, modifiables par des variables d'environnement avant le démarrage
static int clients_max = 100;  // WEBTEL_CLIENTS_MAX
static int inactivite_s = 300; // WEBTEL_INACTIVITE, en secondes

// Remplace *valeur par la variable d'environnement, si elle existe. Retourne -1 si elle est invalide
static int lire_reglage(const char* nom, int* valeur)
{
	const char* texte = getenv(nom);
	if (texte == NULL) return 0;
	char* fin;
	long n = strtol(texte, &fin, 10);
	if (fin == texte || *fin != '\0' || n < 1 || n > 100000)
	{
		fprintf(stderr, "%s doit être un entier entre 1 et 100000\n", nom);
		return -1;
	}
	*valeur = (int)n;
	return 0;
}

// Gestion du signal d'interruption
static atomic_bool arret = false;
static void quitter(int signal) { (void)signal; atomic_store(&arret, true); }

static void formater_adresse_ip(char* stock, size_t taille, ssh_session session)
{
	struct sockaddr_storage adresse;
	socklen_t longueur = sizeof adresse;
	if (getpeername(ssh_get_fd(session), (struct sockaddr*)&adresse, &longueur) != 0
		|| getnameinfo((struct sockaddr*)&adresse, longueur, stock, taille, NULL, 0, NI_NUMERICHOST) != 0)
	{
		snprintf(stock, taille, "inconnue");
	}
}

// Copie un texte fourni par le client en remplaçant les caractères de contrôle,
// qui pourraient sinon perturber le terminal du serveur
static void copier_texte_client(char* destination, size_t taille, const char* source)
{
	snprintf(destination, taille, "%s", source != NULL ? source : "");
	for (char* c = destination; *c != '\0'; c++)
	{
		if ((unsigned char)*c < 32 || *c == 127) *c = '?';
	}
}

// Déroule les échanges du protocole SSH jusqu'à la demande d'un invite de commandes.
// Retourne le canal ouvert, ou NULL si la connexion n'aboutit pas
static ssh_channel negocier(DataSpec* spec, char* utilisateur, size_t taille)
{
	printf("%d> Connexion du client N°%d\n", spec->id_client, spec->id_client);

	if (ssh_handle_key_exchange(spec->session) != SSH_OK)
	{
		fprintf(stderr, "%d> Impossible d'échanger les clefs : %s\n", spec->id_client, ssh_get_error(spec->session));
		return NULL;
	}
	printf("%d> Échange de clefs terminé.\n", spec->id_client);

	ssh_channel canal = NULL;
	bool attente_message = true;
	while(attente_message)
	{
		// Attente bloquante d'un nouveau message
		ssh_message message = ssh_message_get(spec->session);
		if (message == NULL) // Client parti ou trop lent
		{
			fprintf(stderr, "%d> Connexion interrompue avant l'ouverture du site.\n", spec->id_client);
			return NULL; // ssh_free libère aussi le canal
		}
		switch(ssh_message_type(message))
		{
			// Les cas sont dans l'ordre d'envoi par le client de test
			case SSH_REQUEST_SERVICE:
				printf("%d> Le client demande la liste des services.\n", spec->id_client);
				ssh_message_reply_default(message); // rejet
				printf("%d>     On rejette cette demande.\n", spec->id_client);
				break;

			case  SSH_REQUEST_AUTH:
				copier_texte_client(utilisateur, taille, ssh_message_auth_user(message));
				printf("%d> L'utilisateur %s demande à s'authentifier.\n", spec->id_client, utilisateur);
				ssh_message_auth_reply_success(message,0);
				printf("%d>     On accepte sans condition.\n", spec->id_client);
				break;

			// Les "channel" sont une sorte de sous-socket de communication
			// Ils permettent de multiplexer la session
			case SSH_REQUEST_CHANNEL_OPEN:
				printf("%d> Le client demande un canal de communication chiffré...\n", spec->id_client);
				if (canal == NULL && ssh_message_subtype(message) == SSH_CHANNEL_SESSION)
				{
					printf("%d>     ... pour dialoguer.\n", spec->id_client);
					canal = ssh_message_channel_request_open_reply_accept(message);
					printf("%d>     On accepte et on ouvre le canal.\n", spec->id_client);
				}
				else
				{
					printf("%d>     ... pour autre chose (redirection de port, redirection X11, etc.\n", spec->id_client);
					ssh_message_reply_default(message);
					printf("%d>     On refuse.\n", spec->id_client); //Si ça ne marche pas, ne pas répondre
				}
				break;

			case SSH_REQUEST_CHANNEL:
				switch(ssh_message_subtype(message))
				{
					case SSH_CHANNEL_REQUEST_PTY:
						printf("%d> Le client demande un pseudo-terminal.\n", spec->id_client);
						ssh_message_channel_request_reply_success(message);
						printf("%d>     On lui dit de ne pas s'inquiéter.\n", spec->id_client);
						break;

					case SSH_CHANNEL_REQUEST_ENV:
						printf("%d> Le client demande les variables d'environnement.\n", spec->id_client);
						ssh_message_reply_default(message);
						printf("%d>     On refuse.\n", spec->id_client);
						break;

					case SSH_CHANNEL_REQUEST_SHELL:
						printf("%d> Le client demande un invite de commandes.\n", spec->id_client);
						ssh_message_channel_request_reply_success(message);
						printf("%d>     Pas de souci. Mais on va plutôt le connecter à Webtel.\n", spec->id_client);
						attente_message = false; // On arrête d'écouter les messages
						break;

					default:
						printf("%d> Le client demande à transférer des fichiers, exécuter immédiatement une commande, ouvrir une session graphique...\n", spec->id_client);
						ssh_message_reply_default(message);
						printf("%d>     On refuse.\n", spec->id_client);
				}
				break;

			case SSH_REQUEST_GLOBAL:
				printf("%d> Requête non supportée\n", spec->id_client);
				ssh_message_reply_default(message);
				break;

			default:
				ssh_message_reply_default(message);
		} // switch sur le type de message
		ssh_message_free(message);
	} // boucle de traitement des messages

	return canal;
}

static void* session_client(void* arg)
{
	DataSpec* spec = (DataSpec*) arg;
	char utilisateur[64] = "";

	ssh_channel canal = negocier(spec, utilisateur, sizeof utilisateur);
	if (canal != NULL)
	{
		char ip[NI_MAXHOST];
		formater_adresse_ip(ip, sizeof ip, spec->session);
		// la bannière est une sorte de user-agent
		journaliser_connexion(spec->id_client, utilisateur, ssh_get_clientbanner(spec->session), ip);
		printf("%d> Connexion ajoutée au journal.\n", spec->id_client);

		// Démarrage de l'application
		navwebtel(canal, spec->id_client, &arret, inactivite_s);

		ssh_channel_send_eof(canal);
		ssh_channel_close(canal);
	}

	// Fin de la session client
	printf("%d> Déconnexion du client N°%d\n", spec->id_client, spec->id_client);
	ssh_disconnect(spec->session);
	ssh_free(spec->session);
	atomic_store(&spec->termine, true);
	return NULL;
}

// Démarre un thread qui ne reçoit pas les signaux : ils sont traités par main
static int demarrer_thread(DataSpec* spec)
{
	sigset_t signaux, anciens;
	sigemptyset(&signaux);
	sigaddset(&signaux, SIGINT);
	sigaddset(&signaux, SIGTERM);
	pthread_sigmask(SIG_BLOCK, &signaux, &anciens);
	int erreur = pthread_create(&spec->id, NULL, session_client, spec);
	pthread_sigmask(SIG_SETMASK, &anciens, NULL);
	return erreur;
}

// Accepte un client et lui dédie un thread
static void accueillir_client(ssh_bind sshbind, int id_client)
{
	// session est l'équivalent du socket de communication
	ssh_session session = ssh_new();
	if (session == NULL)
	{
		fprintf(stderr, "Erreur : nouvelle session\n");
		return;
	}
	if (ssh_bind_accept(sshbind, session) != SSH_OK) // accept
	{
		fprintf(stderr, "Erreur : accept : %s\n", ssh_get_error(sshbind));
		ssh_free(session);
		return;
	}
	if (compterDataThread() >= clients_max)
	{
		fprintf(stderr, "%d> Client refusé : %d clients sont déjà connectés.\n", id_client, clients_max);
		ssh_free(session); // ferme la connexion
		return;
	}
	long delai = DELAI_CONNEXION_S;
	ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &delai);

	DataThread* thread = ajouterDataThread();
	if (thread == NULL)
	{
		fprintf(stderr, "Erreur : mémoire insuffisante\n");
		ssh_free(session);
		return;
	}
	thread->spec.session = session;
	thread->spec.id_client = id_client;
	if (demarrer_thread(&thread->spec) != 0)
	{
		fprintf(stderr, "Erreur : création d'un thread\n");
		retirerDataThread(thread);
		ssh_free(session);
	}
}

int main(int argc, char **argv)
{
	if (argc != 3)
	{
		fprintf(stderr, "Usage : %s PORT FICHIER_CLEF\n", argv[0]);
		return 1;
	}
	if (lire_reglage("WEBTEL_CLIENTS_MAX", &clients_max) < 0 || lire_reglage("WEBTEL_INACTIVITE", &inactivite_s) < 0)
	{
		return 1;
	}

	struct sigaction action = { .sa_handler = quitter };
	sigemptyset(&action.sa_mask);
	sigaction(SIGINT, &action, NULL); // CTRL-C
	sigaction(SIGTERM, &action, NULL);
	signal(SIGPIPE, SIG_IGN); // Un client qui coupe ne doit pas arrêter le serveur

	// sshbind est l'équivalent du socket d'écoute
	ssh_bind sshbind = ssh_bind_new();
	if (sshbind == NULL)
	{
		fprintf(stderr, "Erreur ssh_bind_new\n");
		return 1;
	}

	// Paramétrage de la connexion : port et clef
	if (ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_BINDPORT_STR, argv[1]) < 0
		|| ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_HOSTKEY, argv[2]) < 0
		|| ssh_bind_listen(sshbind) < 0) // listen
	{
		fprintf(stderr, "%s\n", ssh_get_error(sshbind));
		ssh_bind_free(sshbind);
		return 1;
	}
	printf("Serveur Webtel à l'écoute sur le port %s.\n", argv[1]);
	fflush(stdout);

	struct pollfd ecoute = { .fd = ssh_bind_get_fd(sshbind), .events = POLLIN };
	int id_client = 0;
	while (!atomic_load(&arret)) // Boucle principale, arrêtée par CTRL-C
	{
		// L'attente est limitée pour pouvoir vérifier régulièrement la demande d'arrêt
		int demande = poll(&ecoute, 1, ATTENTE_CLIENT_MS);
		joinDataThread(false); // libère les places des clients partis
		if (demande > 0) accueillir_client(sshbind, id_client++);
	}

	printf("\nArrêt du serveur demandé, déconnexion des clients.\n");
	joinDataThread(true);
	ssh_bind_free(sshbind);
	printf("Tous les clients sont déconnectés. Bye bye !\n");
	return 0;
}
