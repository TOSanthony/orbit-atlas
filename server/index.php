<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

$cfg = atlas_config();
$cat = atlas_catalog();
$games = $cat['games'] ?? [];
$sources = $cat['sources'] ?? [];
$nPatch = 0;
$nDlc = 0;
foreach ($games as $g) {
    foreach ($g['files'] as $f) {
        $nPatch += $f['kind'] === 'patch' ? 1 : 0;
        $nDlc += $f['kind'] === 'dlc' ? 1 : 0;
    }
}
$plural = static fn(int $n, string $one, string $many): string => $n . ' ' . ($n > 1 ? $many : $one);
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
    <a class="logo" href="index.php"><?= atlas_logo_svg() ?><?= h(strtoupper($cfg['site_name'])) ?></a>
    <span class="sp"></span>
    <label class="searchbox">
      <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" aria-hidden="true"><circle cx="11" cy="11" r="7"/><path d="M20 20l-4-4"/></svg>
      <input id="q" type="search" placeholder="Rechercher un jeu" aria-label="Rechercher un jeu" autocomplete="off">
    </label>
    <a class="pill" href="admin.php">Administration</a>
  </header>

  <?php if (!$games): ?>
    <div class="glass empty">
      <h1>Bibliothèque vide</h1>
      <p class="muted">Aucun jeu dans le catalogue pour l'instant. Ouvre l'administration, choisis le dossier de jeux puis lance un scan.</p>
      <p><a class="pill main" href="admin.php">Configurer et scanner</a></p>
    </div>
  <?php else: ?>
    <section class="glass hero">
      <div>
        <h1>Bibliothèque</h1>
        <p><?= h($plural(count($games), 'jeu', 'jeux')) ?> · <?= h($plural($nPatch, 'mise à jour', 'mises à jour')) ?> · <?= h($plural($nDlc, 'DLC', 'DLC')) ?> · mis à jour le <?= h(date('d/m/Y à H:i', strtotime((string)($cat['generated_at'] ?? 'now')))) ?></p>
      </div>
      <span class="status"><i></i>Catalogue à jour</span>
    </section>

    <nav class="filters" aria-label="Filtres">
      <button class="fchip" type="button" data-f="all" aria-pressed="true">Tous</button>
      <button class="fchip" type="button" data-f="patch" aria-pressed="false">Avec mises à jour</button>
      <button class="fchip" type="button" data-f="dlc" aria-pressed="false">Avec DLC</button>
      <button class="fchip" type="button" data-f="nometa" aria-pressed="false">Sans infos en ligne</button>
    </nav>

    <div class="grid" id="grid">
      <?php foreach ($games as $g):
        $hasPatch = (bool)array_filter($g['files'], fn($f) => $f['kind'] === 'patch');
        $hasDlc = (bool)array_filter($g['files'], fn($f) => $f['kind'] === 'dlc');
      ?>
        <a class="card" href="game.php?id=<?= h($g['id']) ?>" data-t="<?= h(mb_strtolower($g['title'])) ?>" data-patch="<?= (int)$hasPatch ?>" data-dlc="<?= (int)$hasDlc ?>" data-nometa="<?= $g['metadata_source'] ? 0 : 1 ?>">
          <div class="cover">
            <?php if ($g['icon']): ?><img loading="lazy" src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
            <?php if ($hasPatch || $hasDlc): ?><span class="badges">
              <?php if ($hasPatch): ?><span class="badge">MàJ</span><?php endif; ?>
              <?php if ($hasDlc): ?><span class="badge">DLC</span><?php endif; ?>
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
(function(){
  var q=document.getElementById('q'),cards=[].slice.call(document.querySelectorAll('#grid .card')),chips=[].slice.call(document.querySelectorAll('.fchip')),f='all';
  function apply(){var v=q.value.trim().toLowerCase();cards.forEach(function(c){var okF=f==='all'||c.dataset[f]==='1',okQ=c.dataset.t.indexOf(v)!==-1;c.style.display=(okF&&okQ)?'':'none'})}
  q.addEventListener('input',apply);
  chips.forEach(function(b){b.addEventListener('click',function(){f=b.dataset.f;chips.forEach(function(x){x.setAttribute('aria-pressed',x===b?'true':'false')});apply()})});
})();
</script>
</body>
</html>
