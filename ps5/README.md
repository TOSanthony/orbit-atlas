# Orbit Atlas · application PS5

Base : [Orbit Store](https://github.com/TOSanthony/orbit-store) (branche `orbit-pkg`), copiée ici et adaptée.
L'interface, l'installation des PKG et le service de téléchargement viennent de cette base ; Orbit Atlas
y branche **ton serveur PHP** comme source de jeux.

## Ce qui marche déjà (compilé par la CI, non testé sur console)

- **Source « My NAS » = serveur Orbit Atlas** : le serveur publie `api.php?r=nas` (index des PKG avec
  jaquettes carrées `icon0`, fonds `pic1`, infos). L'app l'affiche dans ses écrans habituels et
  le payload télécharge les PKG depuis ton serveur.
- **Serveur local en HTTP** : le payload accepte `http://<IP privée>` (10.x, 172.16-31.x, 192.168.x)
  pour cette seule source, sur l'adresse exacte enregistrée. Tout le reste reste en HTTPS.
- **Choix de l'adresse** : Réglages → Sources → My NAS → champ d'adresse (clavier à l'écran).
- **Détection automatique** : bouton « Find Orbit Atlas on my network » : l'app cherche sur le réseau
  local (ports 80, 8080, 8000, 8888) un serveur qui répond à `api.php?r=ping`, dans les dossiers
  `/orbit-atlas/`, `/atlas/`, `/orbit-atlas/server/` ou `/`.

## Pas encore fait

- Écrans propres à Atlas (verre dépoli, captures, fiche détaillée avec vidéos) : l'app garde pour
  l'instant l'interface d'Orbit Store.
- Captures d'écran et vidéos IGDB/RAWG : le serveur les stocke dans `catalog.json`, mais l'app
  ne les lit pas encore (l'index `r=nas` ne les contient pas).
- PKG PS5 : le serveur ne lit pas encore leur contenu (nom et titre déduits du nom de fichier).
- Identité (titre `PPSA99177`, nom, icône) : toujours celle d'Orbit Store ; `sce_sys/` à la racine
  de ce dossier contient l'icône et le `param.json` d'Orbit Atlas, à brancher.

## Build

`.github/workflows/build-ps5.yml` (lancement manuel) : produit le payload et `PPSA99177.ffpkg`
en artefact. Instructions locales : [BUILDING.md](BUILDING.md).

Licence : GPL-3.0 (voir `LICENSE` et `THIRD-PARTY-NOTICES.md`).

## Interface Atlas (première étape)

Nouveau look `Atlas`, par défaut : même structure que Cinema (héros + rangées) mais autre peau (verre bleu-violet, accent turquoise, barre d'onglets en pastille, boutons et cartes arrondis, fond ciel). Pas encore faits : carrousel 3D de l'accueil, grille 5 colonnes de jaquettes carrées, écrans « Première connexion » et visionneuse de captures dessinés dans la maquette.
