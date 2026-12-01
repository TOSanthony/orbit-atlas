# Orbit Atlas · application PS5

**État : pas encore écrite.** Ce dossier contient seulement ce qui est prêt :

- `sce_sys/icon0.png` : icône 512×512 (source : `../design/icon0.svg`)
- `sce_sys/param.json` : brouillon dérivé d'Orbit Store avec `PPSA99178`, `UP9000-PPSA99178_00-ORBITATLASTV0001` et le titre « Orbit Atlas ». Ces identifiants sont des valeurs de départ à confirmer.

## Plan

L'app TV d'Orbit Store (`orbit-store/app/`, C++ avec rendu OpenGL, environ 12 000 lignes) fait déjà l'interface plein écran, la navigation à la manette, les images et la police. Le plus rapide est de la reprendre (GPL-3.0) plutôt que de repartir de zéro :

1. Copier `app/` d'Orbit Store ici et vérifier que le build d'origine passe.
2. Remplacer la source de données : au lieu du service local d'Orbit (`127.0.0.1:34177`, voir `app/src/orbit/api.cpp` et `model.cpp`), un client qui lit `catalog.json` sur le serveur ([contrat](../docs/catalog-schema.md)).
3. Refaire l'accueil et la fiche de jeu avec jaquettes carrées, fond `pic1`, captures et liste des fichiers (jeu, mises à jour, DLC).
4. Gérer le téléchargement et l'installation du PKG : voir comment la branche `orbit-pkg` d'Orbit Store s'y prend, puis réutiliser ou isoler ce morceau.
5. Écran de réglage : adresse du serveur (avec recherche automatique sur le réseau local).
6. CI GitHub Actions (modèle : `orbit-store/.github/workflows/build.yml`) qui produit le PKG installable.

## Ce qu'il faut savoir avant de se lancer

- Je n'ai pas pu compiler pour PS5 depuis mon environnement : le build demande Docker et le SDK PS5, qui passent par la CI. Chaque étape sera à valider sur ta console.
- Le flou « verre dépoli » de la maquette demande un shader dédié dans l'app native, à régler selon les performances.
- Les vidéos YouTube de l'API ne se lisent pas dans l'app native : prévoir les captures, et les mp4 quand ils existent.
