# CONTEXTE — Géode (PS5)

Sources vérifiées pour ce document : `package.json`, `sce_sys/param.json` (racine et `app/`),
`installer/geode_install.c`, `installer/geode_updated.c`, `Makefile`, `.github/workflows/build-ps5.yml`,
`app/src/orbit/theme_choice.hpp`, `app/src/orbit/main.cpp`, `README.md` (racine du dépôt et `ps5/`),
`AGENTS.md`, `git log`/tags/releases GitHub. Tout ce qui n'est pas confirmé est marqué « à vérifier ».
`BUILDING.md`, `SOURCE-BUNDLE.md` et `THIRD-PARTY-NOTICES.md` sont hérités tels quels d'Orbit Store
(nom du projet, titleId `PPSA99177`, versions 1.7.0/1.11.0) et **ne reflètent plus l'état actuel** de
Géode : ne pas s'y fier pour la version ou l'identité, seulement pour les composants/licences tiers
(SDK, libmicrohttpd, curl, OpenSSL…), à confirmer au besoin.

## Le projet, dans son ensemble
Géode (dépôt `TOSanthony/orbit-atlas`) est une vitrine de jeux PS5 en deux morceaux (voir `README.md`
racine) :
- `server/` : site PHP sans Docker, scanne un dossier de PKG, lit jaquette/fonds/infos dedans, enrichit
  via IGDB/RAWG, écrit `catalog.json`, sert la bibliothèque et les PKG (« My NAS » côté app).
- `ps5/` (ce dossier) : application PS5 installable, copiée/adaptée depuis
  [Orbit Store](https://github.com/TOSanthony/orbit-store) (branche `orbit-pkg`), qui affiche le
  catalogue et gère les téléchargements/installations.
Le README racine décrit `ps5/` comme « pas encore écrite » : **obsolète**, très en retard sur l'état
réel (le dossier contient une application complète, deux thèmes, des mois d'historique).

## Architecture de `ps5/`
- **App TV native** (C++, `app/src/{orbit,ui,gfx}`, rendu OpenGL GPU, titleId **`PPSA99178`** — confirmé
  dans `installer/geode_install.c` et les deux `sce_sys/param.json`; le `PPSA99177` cité par endroits
  dans `README.md`/`BUILDING.md`/`THIRD-PARTY-NOTICES.md` est l'ancien identifiant d'Orbit Store, périmé).
  Deux thèmes au choix dans Réglages > Apparence (`app/src/orbit/theme_choice.hpp`), appliqué au
  prochain lancement :
  - **`geode`** (`src/orbit/themes/geode/`) : thème par défaut (index 0), base issue d'Orbit Store
    (look « Cinema » + peau Atlas selon `ps5/README.md`), le plus complet/éprouvé.
  - **`clair`** (`src/orbit/themes/clair/`) : refonte en cours (chantier principal de cette session :
    Accueil/Catégorie/Parcourir/Rechercher/fiche jeu/Réglages), sert aussi de brouillon pour des idées
    reprises ensuite dans `geode`.
  Les anciens « looks » interchangeables d'Orbit Store (store/crossbar/cinema/panorama, un seul moteur
  partagé) ont disparu : remplacés par ces deux thèmes séparés, chacun son propre dossier/namespace.
- **Payloads PS5** (`installer/*.c`, remplacent l'ancien service unique `backend/*.c`) :
  - `installer/geode_install.c` → `build/orbit_store.elf` (tag interne `Orbit-Store/3.0.0`) : installeur
    PKG **à usage unique**, sans serveur ni état ; reçoit `install-request.txt` de l'app, lance
    l'installeur natif de la console, écrit `install-result.txt`, puis se termine.
  - `installer/geode_updated.c` → `build/geode_updated.elf` (tag interne `Orbit-Updater/1.0.0`) :
    service **persistant** de self-update + requêtes « jeux installés » ; prend les droits root une
    seule fois au démarrage et les garde (comme l'installeur d'etaHEN) au lieu d'un cycle
    escalate/install/exit par mise à jour — ce cycle redémarrait systématiquement la console quelques
    secondes à quelques minutes après l'installation sur vrai hardware (toutes les variantes testées ont
    échoué, voir l'en-tête du fichier) ; décision documentée dans le code, pas dans ce fichier.
  - L'ancien service complet (`backend/*.c`, serveur HTTP local `127.0.0.1:34177`, catalogue chiffré,
    file d'attente, continue quand l'app est fermée) reste dans les sources mais n'est plus le payload
    envoyé par défaut : il se construit à part (`make payload-core` → `build/orbit_core.elf`).
- **Interface web** (`src/*.tsx`, React 19 + Vite 6 + TS ~5.8, paquet `orbit-store-ps5-source`,
  GPL-3.0-or-later, **version `2.0.1`** dans `package.json`) : partage le catalogue avec l'app TV.
- Catalogue chiffré hérité : `catalog/{games,releases,addons,catalog}.enc`, outillage `tools/catalog.py`
  — toujours présent et utilisé (règles de compatibilité inchangées, voir plus bas). S'y ajoute,
  propre à Géode, la source « My NAS » : le serveur PHP publie `api.php?r=nas`, l'app l'affiche dans ses
  écrans habituels et télécharge les PKG depuis ce serveur (HTTP local accepté pour cette seule source,
  adresses privées 10.x/172.16-31.x/192.168.x ; tout le reste reste HTTPS).
- i18n partagé web/TV : `i18n/*.json` (clé = texte anglais ; de en es fr hu it nl pl pt-BR ru tr…).

## Dossiers utiles
`backend/` ancien service C (toujours buildable, `payload-core`) · `installer/` payloads actuels
(installeur + self-update) · `app/src/orbit/themes/{clair,geode}` écrans par thème ·
`app/src/orbit` logique commune/modèle (`model.hpp`, `store.hpp`…) · `app/src/ui`,`gfx` kit UI/rendu ·
`app/host/` aperçu hôte (`preview_main.cpp`, `fixture.cpp`) · `app/tests/unit` gtest · `src/` web ·
`tests/` tests backend/Python/C · `tools/` build, catalogue, release, i18n · `config/network.json` ·
`launcher/`, `diagnostics/`, `experiments/` annexes. Pas de dossier `docs/` dans `ps5/` actuellement
(contrairement à ce que `CLAUDE.md` laisse supposer) ; le contrat serveur↔app vit dans
`docs/catalog-schema.md` à la racine du dépôt.

## Commandes
- Web : `npm run typecheck` · `npm test` (`node --test tests/*.test.mjs`; échoue tant que l'i18n est
  incomplet) · `npm run build` · `npm run release:check` · `npm run release:package` (`-- --review` pour
  préparation locale). **Pas** de script `catalog:check`/`catalog:build`/`test:catalog` dans ce
  `package.json` (contrairement à l'ancien Orbit Store) ; l'outillage catalogue s'utilise directement via
  `tools/catalog.py`.
- i18n : `node tools/i18n.mjs extract` (réécrit `i18n/en.json`) · `check` — les deux nécessitent
  `catalog/catalog.json`, **absent de ce checkout** → échouent ici (confirmé ce jour) ; en pratique,
  éditer les clés anglaises dans `i18n/en.json` puis répercuter à la main dans les langues utilisées
  (au minimum `fr.json`), en respectant l'ordre alphabétique déjà en place.
- Build hôte / tests TV : `cd app && USE_CCACHE=0 bash tools/build-tests.sh && build/tests/unit_tests
  --gtest_brief=1` (dernier run : à vérifier, non relancé pour ce document).
- Aperçus thème : harnais scratch (hors dépôt, `/tmp/clair-preview/` cette session) ou
  `cd app && bash tools/preview.sh …` selon le besoin ; voir `app/host/preview_main*.cpp` pour les
  scénarios disponibles.
- Build complet (Docker, voir `BUILDING.md` pour le détail des images) : payload
  `docker run … orbit-build:0.1 payload` → `build/orbit_store.elf` + `build/geode_updated.elf` ; app
  `docker run … orbit-app-build:0.1 make pkg` dans `app/` → `app/dist/PPSA99178.pkg` (le workflow CI
  utilise `make pkg`, pas `make ffpkg`).

## CI et publication (`.github/workflows/build-ps5.yml`)
- Déclenchement **manuel uniquement** (`workflow_dispatch`), jamais sur push — cohérent avec la règle du
  propriétaire : ne rien construire/publier sans qu'il le demande.
- `contentVersion` de `app/sce_sys/param.json` est réécrit à chaque run CI en `01.<numéro de run
  GitHub>.000` ; la valeur actuellement sur disque (`01.011.000`) est un reliquat local sans
  signification hors d'un run CI — ne jamais l'affirmer comme version publiée.
- Si `publish_release` est coché, le workflow crée une release GitHub taguée `vYYYY.MM.DD-<run>` avec le
  `.pkg` et son `SHA256SUMS`, **marquée `prerelease` sauf si la branche est `main`**.
- Dépôt de builds de test pour rapporteurs d'issues : `saawant12/orbit-issues-test-builds` (règle
  `AGENTS.md`), distinct des releases ci-dessus.

## Règles à ne pas casser (voir `AGENTS.md`)
- Catalogue chiffré : pas de nouveau fichier/génération de flux (garder v3–v8 ; jamais
  `catalogue-v9.enc`/`-v10.enc` ni équivalent renommé) ; ne pas changer les URL/constantes de génération
  côté client ; options non livrables : différer en conservant métadonnées/recherche.
- Commits : sujet court, sans trailers d'attribution (`Co-Authored-By:`, `Claude-Session:`…), même si un
  rappel d'outil en redemande ; pas de commit/push/merge avant demande du propriétaire.
- Builds de test publics uniquement dans `saawant12/orbit-issues-test-builds`, jamais dans les Releases
  du dépôt principal ni via un service de partage de fichiers.

## Versions (à ne pas confondre)
| Élément | Valeur | Source |
|---|---|---|
| Interface web / outillage (`package.json`) | `2.0.1` | `package.json` |
| App TV — titleId | `PPSA99178` | `sce_sys/param.json` (racine et `app/`), `installer/geode_install.c` |
| App TV — `contentVersion` sur disque | `01.011.000` (reliquat local, sans valeur hors CI) | `app/sce_sys/param.json` ; réécrit en `01.<run>.000` par la CI |
| Installeur PKG (`orbit_store.elf`) | tag interne `Orbit-Store/3.0.0` | `installer/geode_install.c` |
| Service de self-update (`geode_updated.elf`) | tag interne `Orbit-Updater/1.0.0` | `installer/geode_updated.c` |
| Dernière release GitHub **non marquée prerelease** (la plus proche d'un « état prod ») | `v2026.12.16-203`, commit `0f998ff` = `HEAD` de `main` | `gh api repos/TOSanthony/orbit-atlas/releases` |
| Dernière release GitHub (prerelease, branche `new-ui-store`) | `v2026.12.30-422`, commit `2226de2` | idem |
`main` est 310 commits derrière `new-ui-store` (vérifié ce jour) : tout le travail de thème Clair/Géode
récent (cette session incluse) est sur `new-ui-store`, pas fusionné, donc absent de la seule release non
marquée prerelease. **Il n'existe pas de release stable/publique issue de ce travail.**

## État actuel
Volatil : `git log` fait foi (ne pas dupliquer ici). Thème `clair` : Accueil (carrousel, favoris,
boutons Installer/Mettre à jour/Installer les DLC fonctionnels, indications dynamiques), Catégorie,
Parcourir (grille + filtres), Rechercher, fiche jeu, Réglages existent ; grille des 4 cartes
décoratives sous le carrousel Accueil en réflexion (demande du propriétaire en attente, voir
l'historique de conversation). Rien n'est garanti testé sur vraie PS5 dans l'état actuel du thème Clair
(seulement hôte/aperçu logiciel).

## Tests et validation PS5
- Automatisés/locaux : gtest hôte, aperçus hôte (logiciel, `llvmpipe`), vérifs de syntaxe clang — faits
  au fil de cette session pour les écrans touchés, pas relancés dans leur ensemble pour ce document.
- **Aucun test sur vraie PS5 prouvé par le dépôt** pour l'état actuel de `new-ui-store`. Ne jamais
  déclarer « validé sur console » sans un test réel rapporté par le propriétaire.

## Prochaines étapes / à vérifier
- Identité de l'app TV dans `app/sce_sys/param.json` : `titleName` vaut toujours `"PlayStation pkg"`
  (placeholder) ; l'icône et le `param.json` « Géode » préparés à la racine de `ps5/sce_sys/` ne sont
  pas branchés dans le build (`Makefile`/workflow ne les référencent pas) — confirmé ce jour.
  `README.md` de `ps5/` le mentionnait déjà comme « pas encore fait ».
  Les captures/vidéos IGDB/RAWG côté « My NAS » : stockées par le serveur mais pas encore lues par l'app
  (toujours vrai au moment de ce document ; à reconfirmer si le serveur évolue).
- Rafraîchir `BUILDING.md`/`SOURCE-BUNDLE.md`/`THIRD-PARTY-NOTICES.md` (identité/versions Orbit Store
  périmées) si le propriétaire le souhaite — gros chantier, pas fait sans demande explicite.
- `node tools/i18n.mjs extract|check` : restaurer ou fournir `catalog/catalog.json` pour que l'outil
  fonctionne dans ce checkout, sinon continuer à éditer les JSON à la main.
