# Orbit Atlas

Une vitrine de jeux pour PS5, en deux morceaux :

| Dossier | Rôle | État |
|---|---|---|
| [`server/`](server/) | Site PHP (sans Docker) : scanne ton dossier de PKG, lit jaquette / fonds / infos dans les PKG, récupère captures et vidéos sur IGDB ou RAWG, écrit `catalog.json`, affiche la bibliothèque et sert les PKG | Fonctionnel, testé en local sur de faux PKG |
| [`ps5/`](ps5/) | Application PS5 (PKG installable) qui affiche ce catalogue en plein écran et lance les téléchargements | Pas encore écrite : préparation (icône, `param.json`) et plan dans [`ps5/README.md`](ps5/README.md) |

```
 dossier de PKG ──► [ scanner PHP ] ──► data/catalog.json ──► site web (index.php)
                          ▲                      │
        IGDB / RAWG       │                      └──► app PS5 (lit le JSON, télécharge les PKG)
   (captures + vidéos)────┘
```

- La jaquette (`icon0.png`, carrée) et les fonds (`pic0.png`, `pic1.png`) viennent du PKG lui-même.
- IGDB / RAWG ne fournissent que les captures, les vidéos et les infos texte.
- Tout se règle depuis le navigateur : `admin.php` (mot de passe, clés API, dossier des jeux, bouton de scan).

Le contrat entre le serveur et l'app est décrit dans [`docs/catalog-schema.md`](docs/catalog-schema.md).
L'icône source est dans [`design/icon0.svg`](design/icon0.svg).

Licence : GPL-3.0 (le futur code PS5 sera dérivé d'Orbit Store, lui-même sous GPL-3.0).
