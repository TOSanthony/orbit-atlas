<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

$cfg = atlas_config();
$cat = atlas_catalog();
$games = $cat['games'] ?? [];
$sources = $cat['sources'] ?? [];
header('Content-Type: text/html; charset=utf-8');
?>
<!doctype html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title><?= h($cfg['site_name']) ?></title>
<link rel="stylesheet" href="assets/style.css">
</head>
<body>
<div class="wrap">
  <header class="top">
    <a class="logo" href="index.php">
      <svg width="34" height="34" viewBox="0 0 34 34" fill="none" aria-hidden="true"><circle cx="17" cy="17" r="6" fill="#fff"/><ellipse cx="17" cy="17" rx="15" ry="6" stroke="#2ee6c5" stroke-width="2" transform="rotate(-25 17 17)"/></svg>
      <?= h(strtoupper($cfg['site_name'])) ?>
    </a>
    <span class="sp"></span>
    <input class="search" id="q" type="search" placeholder="Rechercher un jeu" aria-label="Rechercher un jeu" autocomplete="off">
    <a class="pill" href="admin.php">Administration</a>
  </header>

  <?php if (!$games): ?>
    <div class="glass empty">
      <h1>Bibliothèque vide</h1>
      <p class="muted">Aucun jeu dans le catalogue pour l'instant. Ouvre l'administration, choisis le dossier de jeux puis lance un scan.</p>
      <p><a class="pill main" href="admin.php">Configurer et scanner</a></p>
    </div>
  <?php else: ?>
    <h1>Bibliothèque</h1>
    <p class="muted"><?= count($games) ?> jeu<?= count($games) > 1 ? 'x' : '' ?> · mis à jour le <?= h(date('d/m/Y H:i', strtotime((string)($cat['generated_at'] ?? 'now')))) ?></p>
    <div class="grid" id="grid">
      <?php foreach ($games as $g):
        $nPatch = count(array_filter($g['files'], fn($f) => $f['kind'] === 'patch'));
        $nDlc = count(array_filter($g['files'], fn($f) => $f['kind'] === 'dlc'));
      ?>
        <a class="card" href="game.php?id=<?= h($g['id']) ?>" data-t="<?= h(mb_strtolower($g['title'])) ?>">
          <div class="cover">
            <?php if ($g['icon']): ?><img loading="lazy" src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
            <?php if ($nPatch || $nDlc): ?><span class="badges">
              <?php if ($nPatch): ?><span class="badge">MàJ</span><?php endif; ?>
              <?php if ($nDlc): ?><span class="badge">DLC</span><?php endif; ?>
            </span><?php endif; ?>
          </div>
          <span class="t"><?= h($g['title']) ?></span>
        </a>
      <?php endforeach; ?>
    </div>
  <?php endif; ?>

  <footer>
    <?php if (in_array('igdb', $sources, true)): ?>Infos, captures et vidéos : <a href="https://www.igdb.com" rel="noopener">IGDB</a>. <?php endif; ?>
    <?php if (in_array('rawg', $sources, true)): ?>Infos, captures et vidéos : <a href="https://rawg.io" rel="noopener">RAWG</a>. <?php endif; ?>
    Orbit Atlas <?= h(ATLAS_VERSION) ?>
  </footer>
</div>
<script>
const q=document.getElementById('q');
q&&q.addEventListener('input',()=>{const v=q.value.trim().toLowerCase();document.querySelectorAll('#grid .card').forEach(c=>{c.style.display=c.dataset.t.includes(v)?'':'none'})});
</script>
</body>
</html>
