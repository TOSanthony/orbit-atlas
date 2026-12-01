# Contrat `catalog.json` (schéma 1)

C'est le seul lien entre le serveur et l'application PS5 : l'app lit ce JSON puis télécharge images et PKG
à partir des URL relatives qu'il contient (relatives à l'adresse du serveur, ex. `http://192.168.1.20/atlas/`).

| Route | Rôle |
|---|---|
| `api.php?r=ping` | `{ok, name, version, schema}` : test de connexion |
| `api.php?r=catalog` | le catalogue complet |
| `api.php?r=img&id=<TITLE_ID>&k=icon\|pic0\|pic1\|bg\|shot1..9` | images (jaquette carrée, fonds, captures copiées) |
| `api.php?r=file&id=<fileId>` | téléchargement du PKG, avec `Range` (reprise possible) |

```jsonc
{
  "schema": 1,
  "generated_at": "2026-12-01T02:19:57+00:00",
  "server": { "name": "Orbit Atlas", "version": "0.1.0" },
  "sources": ["igdb"],                      // sources en ligne utilisées (attribution à afficher)
  "games": [
    {
      "id": "CUSA00001",                    // = title_id
      "title_id": "CUSA00001",
      "title": "Nebula Drift",
      "icon": "api.php?r=img&id=CUSA00001&k=icon",         // icon0.png du PKG, carrée ; null si absente
      "background": "api.php?r=img&id=CUSA00001&k=bg",     // pic1.png (sinon pic0.png) ; null si absent
      "description": "…", "release_date": "2026-03-14",
      "genres": ["Course"], "modes": ["Multijoueur"],
      "developers": ["…"], "publishers": ["…"],
      "rating": 78.5,                                       // 0..100 ou null
      "screenshots": ["https://…jpg", "api.php?r=img&id=CUSA00001&k=shot1"],
      "videos": [
        { "site": "youtube", "id": "abc123", "name": "Bande-annonce", "url": "https://www.youtube.com/watch?v=abc123" },
        { "site": "mp4", "id": "42", "name": "Trailer", "url": "https://…/trailer.mp4" }
      ],
      "metadata_source": "igdb",                            // ou "rawg" ou null
      "files": [
        { "id": "9f2c1a…", "kind": "game|patch|dlc", "name": "xxx.pkg", "version": "01.00",
          "firmware": "5.05", "content_id": "UP0000-…", "size": 38654705664,
          "download": "api.php?r=file&id=9f2c1a…" }
      ],
      "total_size": 38654705664
    }
  ]
}
```

Règles pour les clients :
- Une URL qui commence par `http` est absolue, sinon elle est relative au serveur.
- Les champs texte peuvent être vides, les listes vides, `icon` / `background` `null` : l'interface doit s'adapter.
- Les vidéos `youtube` ne sont que des liens ; seules les vidéos `mp4` sont lisibles directement.
- La jaquette (`icon0.png`) est carrée (512×512 sur PS4, souvent 1024×1024 sur PS5).
