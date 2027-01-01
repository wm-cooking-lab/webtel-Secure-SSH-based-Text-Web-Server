# WebTel

[![CI](https://github.com/wm-cooking-lab/webtel-Secure-SSH-based-Text-Web-Server/actions/workflows/ci.yml/badge.svg)](https://github.com/wm-cooking-lab/webtel-Secure-SSH-based-Text-Web-Server/actions/workflows/ci.yml)

A small text-only website that you visit with SSH instead of a browser. The server is written in C with POSIX threads and [libssh](https://www.libssh.org/).

Visitors connect with any SSH client and type short commands to move between pages. The pages and the code comments are in French.

```text
$ ssh -p 2222 localhost

---------------------------------index.nwt---------------------------------

    Webtel

Webtel permet de créer des sites publics accessibles via SSH.
...
d
---------------------------------documentation.nwt---------------------------------
```

## Quick start

You need Linux or WSL. On Debian or Ubuntu:

```sh
sudo apt install build-essential libssh-dev openssh-client
make
ssh-keygen -t rsa -b 2048 -m PEM -f rsa.key -N ""
./webteld 2222 rsa.key
```

From another terminal, connect with `ssh -p 2222 localhost`.

| Command | Effect |
|---|---|
| `H` | Go to the home page |
| `Q` | Disconnect |
| Letters in parentheses, such as `(d)` | Open the linked page |
| Enter alone | Go back, on most pages |

Stop the server with Ctrl+C. It disconnects the visitors and exits.

## Write a page

Pages are text files in `nwt/`:

```text
# Page title
/ This comment is not displayed
Read the (d)ocumentation.
:d documentation.nwt
: index.nwt
```

A line starting with `:` links a command to a page. The last line links the empty command, which is Enter alone.

## How it works

```mermaid
flowchart TD
    Client[SSH client] -->|encrypted session| Main[webteld.c: accepts connections]
    Main -->|one thread per client| Nav[navwebtel.c: reads commands]
    Nav --> Pages[(nwt pages)]
    Nav --> Logs[journal.c: CSV logs]
```

- **libssh handles the encryption.** The project covers what happens above it: sessions, navigation and logging.
- **Each visitor has a thread.** A slow visitor does not block the others. Finished threads are joined and freed while the server runs.
- **A mutex protects each log file.** Text sent by visitors is escaped before it is written.

## Security

- **The site is public.** The server accepts every user name without a password. SSH encrypts the traffic but does not restrict who can read the pages.
- **Visitors are logged.** `connexions.csv` stores their IP address, user name and SSH client. `commandes.csv` and `pages.csv` store what they type and read.
- **Visitors are limited.** The server accepts 100 visitors at a time and disconnects those who type nothing for 5 minutes. Set `WEBTEL_CLIENTS_MAX` and `WEBTEL_INACTIVITE` (in seconds) before starting it to change these limits.
- **Keep `rsa.key` private.** Git ignores it.

## Tests

`make test` starts a local server and visits it with a real SSH client. GitHub runs it on every push to `main`, with and without memory checks (AddressSanitizer and UndefinedBehaviorSanitizer).

## Authors

Tao-Kann Martin and Walid Mouh Mouh, for the systems programming course at École des Mines de Saint-Étienne (ISMIN).

The thread list module (`datathread`) comes from the course material by P. Lalevée and was adapted for this project.
