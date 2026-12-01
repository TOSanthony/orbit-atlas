<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

$cfg = atlas_config();
$cat = atlas_catalog();
$id = atlas_safe_id((string)($_GET['id'] ?? ''));
$g = null;
foreach (($cat['games'] ?? []) as $x) {
    if ($x['id'] === $id) {
        $g = $x;
        break;
    }
}
if (!$g) {
    http_response_code(404);
}
$kindLabel = ['game' => 'Jeu', 'patch' => 'Mise à jour', 'dlc' => 'DLC'];
header('Content-Type: text/html; charset=utf-8');
?>
<!doctype html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title><?= h($g['title'] ?? 'Jeu introuvable') ?> · <?= h($cfg['site_name']) ?></title>
<link rel="stylesheet" href="assets/style.css">
</head>
<body<?= ($g && $g['background']) ? ' class="has-bg" style="--bg:url(\'' . h($g['background']) . '\')"' : '' ?>>
<div class="wrap">
  <header class="top">
    <a class="pill" href="index.php">&larr; Bibliothèque</a>
    <span class="sp"></span>
    <a class="pill" href="admin.php">Administration</a>
  </header>

<?php if (!$g): ?>
  <div class="glass empty"><h1>Jeu introuvable</h1><p><a class="pill main" href="index.php">Retour</a></p></div>
<?php else: ?>
  <div class="detail">
    <div class="cover">
      <?php if ($g['icon']): ?><img src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
    </div>
    <div>
      <h1><?= h($g['title']) ?></h1>
      <div class="muted">
        <?= h(implode(' · ', array_filter([implode(', ', $g['developers']), $g['release_date'] ? date('d/m/Y', strtotime($g['release_date'])) : '', $g['title_id']]))) ?>
      </div>
      <div class="chips">
        <?php foreach (array_merge($g['genres'], $g['modes']) as $c): ?><span class="chip"><?= h($c) ?></span><?php endforeach; ?>
        <?php if ($g['rating'] !== null): ?><span class="chip">Note <?= h((string)round((float)$g['rating'])) ?>/100</span><?php endif; ?>
      </div>
      <?php if ($g['description']): ?><p style="max-width:70ch"><?= nl2br(h($g['description'])) ?></p><?php endif; ?>
    </div>
  </div>

  <section class="glass sec">
    <h2>Fichiers (<?= count($g['files']) ?> · <?= h(atlas_format_size((int)$g['total_size'])) ?>)</h2>
    <?php foreach ($g['files'] as $f): ?>
      <div class="file">
        <div class="i">
          <div class="kind"><?= h($kindLabel[$f['kind']] ?? $f['kind']) ?></div>
          <div class="n"><?= h($f['name']) ?></div>
          <div class="muted" style="font-size:14px"><?= h(implode(' · ', array_filter([$f['version'] ? 'v' . $f['version'] : '', atlas_format_size((int)$f['size']), $f['firmware'] ? 'firmware ' . $f['firmware'] : '']))) ?></div>
        </div>
        <a class="pill main" href="<?= h($f['download']) ?>" download>Télécharger le PKG</a>
      </div>
    <?php endforeach; ?>
  </section>

  <?php if ($g['videos']): ?>
  <section class="glass sec">
    <h2>Vidéos</h2>
    <div class="shots">
      <?php foreach ($g['videos'] as $v): ?>
        <?php if ($v['site'] === 'youtube'): ?>
          <a class="vid" href="<?= h($v['url']) ?>" target="_blank" rel="noopener noreferrer">
            <img src="https://img.youtube.com/vi/<?= h($v['id']) ?>/hqdefault.jpg" alt="" loading="lazy"><span>&#9654; <?= h($v['name']) ?></span>
          </a>
        <?php else: ?>
          <video controls preload="none" src="<?= h($v['url']) ?>"></video>
        <?php endif; ?>
      <?php endforeach; ?>
    </div>
  </section>
  <?php endif; ?>

  <?php if ($g['screenshots']): ?>
  <section class="glass sec">
    <h2>Captures d'écran</h2>
    <div class="shots">
      <?php foreach ($g['screenshots'] as $s): ?><a href="<?= h($s) ?>" target="_blank" rel="noopener"><img src="<?= h($s) ?>" alt="" loading="lazy"></a><?php endforeach; ?>
    </div>
  </section>
  <?php endif; ?>

  <footer>
    <?php if ($g['metadata_source'] === 'igdb'): ?>Infos, captures et vidéos : <a href="https://www.igdb.com" rel="noopener">IGDB</a>.<?php endif; ?>
    <?php if ($g['metadata_source'] === 'rawg'): ?>Infos, captures et vidéos : <a href="https://rawg.io" rel="noopener">RAWG</a>.<?php endif; ?>
  </footer>
<?php endif; ?>
</div>
</body>
</html>
