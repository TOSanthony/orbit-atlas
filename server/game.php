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
$kindLabel = ['game' => 'Jeu', 'patch' => 'Mise à jour', 'dlc' => 'DLC', 'app' => 'App'];
$main = null;
$fw = '';
if ($g) {
    foreach ($g['files'] as $f) {
        if ($f['kind'] === 'game') {
            $main = $f;
            $fw = $f['firmware'];
            break;
        }
    }
    $main ??= $g['files'][0] ?? null;
}
$platform = $g ? atlas_platform($g['title_id']) : '';
$meta = $g ? array_filter([
    'Plateforme' => $platform,
    'Identifiant' => $g['title_id'],
    'Développeur' => implode(', ', $g['developers']),
    'Éditeur' => implode(', ', $g['publishers']),
    'Date de sortie' => $g['release_date'] ? date('d/m/Y', strtotime($g['release_date'])) : '',
    'Modes' => implode(', ', $g['modes']),
    'Firmware requis' => $fw,
    'Taille totale' => atlas_format_size((int)$g['total_size']),
    'Source des infos' => $g['metadata_source'] ? strtoupper($g['metadata_source']) : '',
]) : [];
header('Content-Type: text/html; charset=utf-8');
?>
<!doctype html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title><?= h($g['title'] ?? 'Jeu introuvable') ?> · <?= h($cfg['site_name']) ?></title>
<link rel="stylesheet" href="assets/style.css">
<?= atlas_pwa_head() ?>
</head>
<body>
<div class="wrap">
<?php if ($g): ?>
  <?php if ($g['background']): ?>
    <div class="keyart img" style="background-image:url('<?= h($g['background']) ?>')"></div>
  <?php else: ?>
    <div class="keyart"><svg width="900" height="560" viewBox="0 0 900 560" fill="none" aria-hidden="true"><circle cx="620" cy="260" r="150" fill="#0b0e22" fill-opacity=".5"/><ellipse cx="620" cy="260" rx="330" ry="80" stroke="#2ee6c5" stroke-opacity=".85" stroke-width="3" transform="rotate(-20 620 260)"/><ellipse cx="620" cy="260" rx="270" ry="60" stroke="#fff" stroke-opacity=".35" stroke-width="2" transform="rotate(-20 620 260)"/><circle cx="840" cy="150" r="13" fill="#2ee6c5"/></svg></div>
  <?php endif; ?>
<?php endif; ?>

  <header class="top">
    <a class="pill" href="index.php"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg>Bibliothèque</a>
    <span class="sp"></span>
    <a class="pill" href="admin.php">Administration</a>
  </header>

<?php if (!$g): ?>
  <div class="glass empty"><h1>Jeu introuvable</h1><p><a class="pill main" href="index.php">Retour</a></p></div>
<?php else: ?>
  <section class="detail">
    <div class="cover">
      <?php if ($g['icon']): ?><img src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
    </div>
    <div class="info">
      <span class="kicker"><?= h(implode(' · ', array_filter([$platform, $g['title_id']]))) ?></span>
      <h1><?= h($g['title']) ?></h1>
      <?php $sub = implode(' · ', array_filter([implode(', ', $g['developers']), $g['release_date'] ? date('d/m/Y', strtotime($g['release_date'])) : ''])); ?>
      <?php if ($sub): ?><p class="muted" style="margin:0;font-size:17px"><?= h($sub) ?></p><?php endif; ?>
      <div class="chips">
        <?php foreach (array_merge($g['genres'], $g['modes']) as $c): ?><span class="chip"><?= h($c) ?></span><?php endforeach; ?>
        <?php if ($g['rating'] !== null): ?><span class="chip ok">Note <?= h((string)round((float)$g['rating'])) ?>/100</span><?php endif; ?>
      </div>
      <div class="actions">
        <?php if ($main): ?>
          <a class="pill main big" href="<?= h($main['download']) ?>" download>
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M12 4v11M7 11l5 5 5-5M5 20h14"/></svg>
            Télécharger <?= $main['kind'] === 'game' ? 'le jeu' : 'le PKG' ?> · <?= h(atlas_format_size((int)$main['size'])) ?></a>
        <?php endif; ?>
        <?php if (count($g['files']) > 1): ?><a class="pill big" href="#fichiers">Voir les <?= count($g['files']) ?> fichiers</a><?php endif; ?>
      </div>
    </div>
  </section>

  <div class="layout">
    <div class="col">
      <?php if ($g['description']): ?>
      <section class="glass sec">
        <h2>À propos de ce jeu</h2>
        <p class="desc"><?= nl2br(h($g['description'])) ?></p>
      </section>
      <?php endif; ?>

      <section class="glass sec" id="fichiers">
        <h2>Fichiers · <?= count($g['files']) ?> · <?= h(atlas_format_size((int)$g['total_size'])) ?></h2>
        <?php foreach ($g['files'] as $f): ?>
          <div class="file">
            <div class="i">
              <span class="kind"><?= h($kindLabel[$f['kind']] ?? $f['kind']) ?></span>
              <span class="n"><?= h($f['name']) ?></span>
              <span class="muted" style="font-size:14px"><?= h(implode(' · ', array_filter([$f['version'] ? 'v' . $f['version'] : '', atlas_format_size((int)$f['size']), $f['firmware'] ? 'firmware ' . $f['firmware'] : '']))) ?></span>
            </div>
            <a class="pill main" href="<?= h($f['download']) ?>" download>Télécharger le PKG</a>
          </div>
        <?php endforeach; ?>
        <p class="muted" style="margin:4px 0 0;font-size:13px">Le téléchargement reprend là où il s'est arrêté si la connexion coupe.</p>
      </section>

      <?php if ($g['videos']): ?>
      <section class="glass sec">
        <h2>Vidéos</h2>
        <div class="tiles">
          <?php foreach ($g['videos'] as $v): ?>
            <?php if ($v['site'] === 'youtube'): ?>
              <a class="vid" href="<?= h($v['url']) ?>" target="_blank" rel="noopener noreferrer">
                <img src="https://img.youtube.com/vi/<?= h($v['id']) ?>/hqdefault.jpg" alt="" loading="lazy">
                <span class="play"><svg width="22" height="22" viewBox="0 0 16 16" aria-hidden="true"><path d="M4 2l10 6-10 6z" fill="#fff"/></svg></span>
                <span class="cap"><span><?= h($v['name']) ?></span><span>YouTube</span></span>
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
        <div class="tiles">
          <?php foreach ($g['screenshots'] as $s): ?><a href="<?= h($s) ?>" target="_blank" rel="noopener"><img src="<?= h($s) ?>" alt="" loading="lazy"></a><?php endforeach; ?>
        </div>
      </section>
      <?php endif; ?>
    </div>

    <aside class="glass side">
      <h2>Informations</h2>
      <?php foreach ($meta as $k => $v): ?>
        <div class="r"><span><?= h($k) ?></span><span><?= h((string)$v) ?></span></div>
      <?php endforeach; ?>
    </aside>
  </div>

  <footer>
    <?php if ($g['metadata_source'] === 'igdb'): ?>Infos, captures et vidéos : <a href="https://www.igdb.com" rel="noopener">IGDB</a>. <?php endif; ?>
    <?php if ($g['metadata_source'] === 'rawg'): ?>Infos, captures et vidéos : <a href="https://rawg.io" rel="noopener">RAWG</a>. <?php endif; ?>
    Jaquette et fonds : fichier PKG.
  </footer>
<?php endif; ?>
</div>
<script src="assets/pwa.js"></script>
</body>
</html>
