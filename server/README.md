# Orbit Atlas · serveur PHP

PHP seul, sans Docker, sans base de données. Les données sont des fichiers dans `data/`.

## Prérequis

- PHP 8.0 ou plus récent, avec les extensions `curl`, `mbstring`, `iconv` (et `json`, `session`).
- Un serveur web : Web Station sur Synology (Apache ou nginx), ou `php -S` pour tester.
- Le compte du serveur web doit pouvoir **écrire** dans `server/data/` et **lire** le dossier de jeux.

## Installation sur un Synology (Web Station)

1. Copie le dossier `server/` dans un dossier partagé web, par exemple `/volume1/web/atlas/`.
2. Dans Web Station, crée un service web (PHP 8.x) qui pointe vers ce dossier. Dans le profil PHP, coche les extensions `curl`, `mbstring`, `iconv`.
3. Ajoute le dossier des jeux (par exemple `/volume1/games`) et `/volume1/web/atlas/data` à `open_basedir` dans le profil PHP, sinon PHP refusera de lire les PKG.
4. Donne les droits à l'utilisateur du serveur web (souvent `http`) : lecture sur le dossier de jeux, écriture sur `data/`.
5. Ouvre `http://ip-du-nas/atlas/admin.php`, choisis un mot de passe, puis renseigne le dossier des jeux et lance le scan.

Avec nginx, `data/.htaccess` n'est pas pris en compte : bloque l'accès web à `/atlas/data/` dans la configuration, ou place les données ailleurs avec la variable d'environnement `ATLAS_DATA`.

## Test local

```sh
python3 tests/make-test-pkgs.py /tmp/atlas-games     # faux PKG, sans contenu de jeu
ATLAS_DATA=/tmp/atlas-data PHP_CLI_SERVER_WORKERS=4 php -S 127.0.0.1:8099
# puis http://127.0.0.1:8099/admin.php
```

`PHP_CLI_SERVER_WORKERS` évite que le suivi de progression soit bloqué pendant un scan.

## IGDB ou RAWG

- **IGDB** : crée une application sur dev.twitch.tv, puis recopie le Client ID et le Client Secret dans l'administration.
- **RAWG** : crée une clé sur rawg.io/apidocs. RAWG demande de citer la source : le site le fait en pied de page.
- Lis les conditions d'utilisation de chaque service avant de copier leurs captures sur ton serveur (option « Copier les captures »).
- Sans clé, le catalogue marche quand même, avec seulement ce qui est dans les PKG.
- Les vidéos IGDB sont des liens YouTube (ouverts dans un nouvel onglet). Seules certaines vidéos RAWG sont des fichiers mp4 lisibles directement.

## Ce qui est lu dans les PKG

| Source | Contenu |
|---|---|
| PKG PS4 (en-tête `CNT`) | `PARAM.SFO` (titre, TITLE_ID, version, firmware, catégorie), `icon0.png`, `pic0.png`, `pic1.png`, seulement dans les entrées non chiffrées |
| Fichiers voisins du PKG | `param.sfo` ou `param.json`, `icon0.png`, `pic0.png`, `pic1.png` dans le même dossier |
| Nom du fichier | identifiant `CUSA…` / `PPSA…`, mots `update` / `dlc` |

Limites connues :
- Les identifiants d'entrées du conteneur PS4 (`0x1000`, `0x1200`, `0x1220`, `0x1241`) sont écrits de mémoire et validés seulement sur des fichiers de test fabriqués ici. À vérifier sur de vrais PKG.
- Le format des PKG PS5 n'est pas encore lu. Tant que ce n'est pas branché, utilise les fichiers voisins ou le nom du fichier.

## Sécurité

- Le site de lecture (`index.php`, `game.php`, `api.php`) est sans mot de passe : réserve-le à ton réseau local.
- `admin.php` est protégé par mot de passe (haché), jeton CSRF et session.
- Les clés API ne sont jamais renvoyées dans les pages.
- Les PKG ne sont servis que s'ils sont dans le dossier configuré, par identifiant et non par chemin.

## Installer comme application

Le site est une PWA (manifest.php, sw.js, icons/). Sur Android (Chrome) un bouton « Installer l'app » apparaît ; sur iPhone : Partager > Sur l'écran d'accueil. L'installation complète demande une adresse en HTTPS (reverse proxy du Synology) ; en HTTP simple, seul le raccourci avec icône est possible.
