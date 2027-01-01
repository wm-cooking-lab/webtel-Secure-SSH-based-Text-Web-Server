#!/usr/bin/env bash
# Lance un serveur Webtel local et le visite avec un vrai client SSH.
# Usage : make test
set -u

racine=$(cd "$(dirname "$0")/.." && pwd)
port=${PORT:-2299}
dossier=$(mktemp -d)
serveur=
echecs=0

terminer() {
	[ -n "$serveur" ] && kill -9 "$serveur" 2>/dev/null
	rm -rf "$dossier"
}
trap terminer EXIT

verifier() { # verifier "description" commande...
	local description=$1
	shift
	if "$@"; then
		echo "ok     $description"
	else
		echo "ÉCHEC  $description"
		echecs=$((echecs + 1))
	fi
}

client() { # client UTILISATEUR < touches
	timeout 8 ssh -tt -p "$port" -l "$1" -F /dev/null -o LogLevel=ERROR \
		-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null 127.0.0.1 2>&1
}

taper() { # envoie chaque argument après une courte pause
	sleep 0.6
	for touches in "$@"; do
		printf '%b' "$touches"
		sleep 0.2
	done
}

# Vrai si la visite s'est bien terminée et que le serveur y a survécu
survit() { contient "$1" "Déconnexion." && sleep 0.3 && en_vie; }
contient() { grep -qaF -- "$2" <<< "$1"; }
absent() { ! contient "$1" "$2"; }
en_vie() { kill -0 "$serveur" 2>/dev/null; }
arrete() { ! en_vie; }
journal_court() { en_vie && [ "$(wc -l < commandes.csv)" -lt 50 ]; }

demarrer() { # demarrer [VARIABLE=valeur...]
	env "$@" "$racine/webteld" "$port" rsa.key > serveur.log 2>&1 &
	serveur=$!
	for _ in $(seq 50); do
		grep -q "l'écoute" serveur.log && break
		sleep 0.1
	done
}

# Le serveur lit nwt/ et écrit ses journaux dans le dossier courant
cp -r "$racine/nwt" "$dossier/"
cd "$dossier" || exit 1
ssh-keygen -q -t rsa -b 2048 -m PEM -f rsa.key -N ""
demarrer

sortie=$(taper 'd\r' 'H\r' 'Q\r' | client alice)
verifier "navigation vers la documentation" contient "$sortie" "-documentation.nwt-"
verifier "déconnexion avec Q" contient "$sortie" "Déconnexion."
verifier "connexion journalisée" grep -q '"127.0.0.1","alice"' connexions.csv

sortie=$(taper 'x\r' 'dd\x7f\r' 'Q\r' | client bob)
verifier "commande inconnue signalée" contient "$sortie" "Commande inconnue."
verifier "retour arrière pris en compte" contient "$sortie" "-documentation.nwt-"

taper '"a\r' 'Q\r' | client bob > /dev/null
verifier "guillemets échappés dans le journal" grep -qF '"""a"' commandes.csv

long=$(printf 'A%.0s' $(seq 300))
sortie=$(taper "$long\r" 'Q\r' | client bob)
verifier "commande de 300 caractères" survit "$sortie"

sortie=$(taper 'Q\r' | client '%s%s%s%s%n')
verifier "nom d'utilisateur avec des formats printf" survit "$sortie"

sortie=$(taper 'Q\r' | client "$long")
verifier "nom d'utilisateur de 300 caractères" survit "$sortie"

sleep 5 | timeout -s KILL 1 ssh -tt -p "$port" -F /dev/null -o LogLevel=ERROR \
	-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null 127.0.0.1 > /dev/null 2>&1 &
sleep 2
verifier "coupure brutale : le journal ne se remplit pas" journal_court

exec 3<> "/dev/tcp/127.0.0.1/$port" # client muet, encore connecté
sortie=$(taper 'Q\r' | client carol)
verifier "un client muet ne bloque pas les autres" contient "$sortie" "Déconnexion."
exec 3>&-

verifier "serveur toujours en vie" en_vie

(sleep 6 | client dave > /dev/null) &
sleep 1
kill -INT "$serveur"
for _ in $(seq 30); do
	en_vie || break
	sleep 0.1
done
verifier "arrêt avec CTRL-C, même avec un client connecté" arrete
wait "$serveur"
verifier "code de retour nul" [ $? -eq 0 ]

# Limites : deux clients au plus, deux secondes d'inactivité
demarrer WEBTEL_CLIENTS_MAX=2 WEBTEL_INACTIVITE=2
(sleep 6 | client erin > erin.txt) &
(taper 'H\r' '' '' '' 'H\r' '' '' '' 'H\r' '' '' '' 'H\r' '' '' '' 'Q\r' | client frank > frank.txt) &
frank=$!
sleep 1.2
sortie=$(taper 'Q\r' | client gina)
verifier "troisième client refusé" grep -q "Client refusé" serveur.log
verifier "le client refusé ne voit pas le site" absent "$sortie" "index.nwt"
wait "$frank"
verifier "client inactif déconnecté" contient "$(cat erin.txt)" "Déconnexion pour inactivité."
verifier "client actif conservé" contient "$(cat frank.txt)" "Déconnexion."
sortie=$(taper 'Q\r' | client gina)
verifier "place libérée après un départ" contient "$sortie" "Déconnexion."
kill -INT "$serveur"
wait "$serveur"
verifier "arrêt propre avec les limites" [ $? -eq 0 ]
serveur=

WEBTEL_CLIENTS_MAX=abc "$racine/webteld" "$port" rsa.key > /dev/null 2>&1
verifier "réglage invalide refusé" [ $? -eq 1 ]

if [ "$echecs" -gt 0 ]; then
	echo "$echecs échec(s). Journal du serveur :"
	tail -n 40 serveur.log
	exit 1
fi
echo "Tous les tests passent."
