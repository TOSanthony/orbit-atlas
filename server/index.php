<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

$cfg = atlas_config();
$cat = atlas_catalog();
$games = $cat['games'] ?? [];
$sources = $cat['sources'] ?? [];
// Trois vues : les jeux (un groupe qui contient au moins un PKG de jeu), puis les DLC et les
// mises à jour, listés fichier par fichier.
$baseGames = [];
$dlcs = [];
$patches = [];
$apps = [];
foreach ($games as $g) {
    $hasBase = false;
    foreach ($g['files'] as $f) {
        if ($f['kind'] === 'game') {
            $hasBase = true;
        } elseif ($f['kind'] === 'dlc') {
            $dlcs[] = [$g, $f];
        } elseif ($f['kind'] === 'patch') {
            $patches[] = [$g, $f];
        } elseif ($f['kind'] === 'app') {
            $apps[] = [$g, $f];
        }
    }
    if ($hasBase) {
        $baseGames[] = $g;
    }
}
// DLC regroupés par jeu (plus de mille fichiers : une liste à plat serait ingérable).
$dlcGroups = [];
foreach ($games as $g) {
    $rows = array_values(array_filter($g['files'], fn($f) => $f['kind'] === 'dlc'));
    if ($rows) {
        $dlcGroups[] = [$g, $rows];
    }
}
usort($dlcGroups, fn($a, $b) => strcmp($a[0]['title_id'], $b[0]['title_id'])); // par code : CUSA… puis PPSA…
$nPatch = count($patches);
$nDlc = count($dlcs);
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
<?= atlas_pwa_head() ?>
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
    <button class="pill" id="install" type="button" hidden>Installer l'app</button>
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
        <p><?= h($plural(count($baseGames), 'jeu', 'jeux')) ?> · <?= h($plural($nPatch, 'mise à jour', 'mises à jour')) ?> · <?= h($plural($nDlc, 'DLC', 'DLC')) ?> · mis à jour le <?= h(date('d/m/Y à H:i', strtotime((string)($cat['generated_at'] ?? 'now')))) ?></p>
      </div>
      <span class="status"><i></i>Catalogue à jour</span>
    </section>

    <nav class="filters" aria-label="Catégories">
      <button class="fchip" type="button" data-tab="games" aria-pressed="true">Jeux · <?= count($baseGames) ?></button>
      <button class="fchip" type="button" data-tab="dlc" aria-pressed="false">DLC · <?= $nDlc ?> (<?= count($dlcGroups) ?> jeux)</button>
      <button class="fchip" type="button" data-tab="patch" aria-pressed="false">Mises à jour · <?= $nPatch ?></button>
      <button class="fchip" type="button" data-tab="app" aria-pressed="false">Apps · <?= count($apps) ?></button>
      <span class="sp"></span>
      <button class="fchip" type="button" id="nometa" aria-pressed="false">Sans infos en ligne</button>
    </nav>

    <div class="grid" id="grid" data-pane="games">
      <?php foreach ($baseGames as $g):
        $hasPatch = (bool)array_filter($g['files'], fn($f) => $f['kind'] === 'patch');
        $hasDlc = (bool)array_filter($g['files'], fn($f) => $f['kind'] === 'dlc');
        $plat = ($g['platform'] ?? '') ?: atlas_platform((string)$g['title_id']);
        $gver = '';
        foreach ($g['files'] as $gf) {
            if ($gf['kind'] === 'game' && !empty($gf['version'])) { $gver = (string)$gf['version']; break; }
        }
      ?>
        <a class="card" href="game.php?id=<?= h($g['id']) ?>" data-t="<?= h(mb_strtolower($g['title'])) ?>" data-nometa="<?= $g['metadata_source'] ? 0 : 1 ?>">
          <div class="cover">
            <?php if ($g['icon']): ?><img loading="lazy" src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
            <span class="badges">
              <?php if ($plat): ?><span class="badge"><?= h($plat) ?></span><?php endif; ?>
              <?php if ($gver !== ''): ?><span class="badge">v<?= h(ltrim($gver, 'vV')) ?></span><?php endif; ?>
              <?php if ($hasPatch): ?><span class="badge">MàJ</span><?php endif; ?>
              <?php if ($hasDlc): ?><span class="badge">DLC</span><?php endif; ?>
            </span>
          </div>
          <span class="t"><?= h($g['title']) ?></span>
        </a>
      <?php endforeach; ?>
    </div>

    <div class="dlist" data-pane="dlc" hidden>
      <?php if (!$dlcGroups): ?><p class="muted">Rien dans cette catégorie.</p><?php endif; ?>
      <?php foreach ($dlcGroups as [$g, $rows]):
        $plat = ($g['platform'] ?? '') ?: atlas_platform((string)$g['title_id']);
        $sum = array_sum(array_column($rows, 'size'));
      ?>
        <details class="dgroup glass" data-t="<?= h(mb_strtolower($g['title'] . ' ' . $g['title_id'])) ?>" data-nometa="<?= $g['metadata_source'] ? 0 : 1 ?>">
          <summary>
            <span class="dcov"><?php if ($g['icon']): ?><img loading="lazy" src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?></span>
            <span class="dtitle"><span class="dcode"><?= h($g['title_id']) ?></span> <?= h($g['title']) ?><?php if ($plat): ?> <span class="badge2" style="height:22px;padding:0 8px;font-size:11px"><?= h($plat) ?></span><?php endif; ?></span>
            <span class="muted dcount"><?= count($rows) ?> DLC · <?= h(atlas_format_size((int)$sum)) ?></span>
          </summary>
          <div class="drows">
            <?php foreach ($rows as $f):
              $label = (string)($f['title'] ?? '');
              $code = preg_match('/_\d{2}-([A-Z0-9]{16})/', (string)$f['name'], $cm) ? $cm[1] : '';
              if ($label === '' || preg_match('/^[A-Z]{2}\d{4}[ -]/', $label)) {
                  $label = $code !== '' ? $code : preg_replace('/\.pkg$/i', '', (string)$f['name']);
              } elseif ($code !== '' && stripos(str_replace(' ', '', $label), $code) === false) {
                  $label .= ' · ' . $code;
              }
            ?>
              <a class="drow" href="<?= h($f['download']) ?>" data-t="<?= h(mb_strtolower($label)) ?>">
                <span class="dname"><?= h($label) ?></span>
                <span class="muted"><?= $f['version'] ? 'v' . h(ltrim($f['version'], 'vV')) . ' · ' : '' ?><?= h(atlas_format_size((int)$f['size'])) ?></span>
              </a>
            <?php endforeach; ?>
          </div>
        </details>
      <?php endforeach; ?>
    </div>

    <?php foreach (['patch' => $patches, 'app' => $apps] as $pane => $list): ?>
    <div class="grid" data-pane="<?= $pane ?>" hidden>
      <?php if (!$list): ?><p class="muted">Rien dans cette catégorie.</p><?php endif; ?>
      <?php foreach ($list as [$g, $f]):
        $label = $pane === 'dlc' ? ($f['title'] ?? '') : '';
        if ($label === '' || preg_match('/^[A-Z]{2}\d{4}[ -]/', $label)) {
            $label = $g['title'];
        }
      ?>
        <a class="card" href="game.php?id=<?= h($g['id']) ?>#fichiers" data-t="<?= h(mb_strtolower($label . ' ' . $g['title'])) ?>" data-nometa="<?= $g['metadata_source'] ? 0 : 1 ?>">
          <div class="cover">
            <?php if ($g['icon']): ?><img loading="lazy" src="<?= h($g['icon']) ?>" alt=""><?php else: ?><?= h(mb_strtoupper(mb_substr($g['title'], 0, 2))) ?><?php endif; ?>
            <span class="badges"><span class="badge"><?= ['dlc' => 'DLC', 'patch' => 'MàJ', 'app' => 'App'][$pane] ?></span><?php if ($f['version']): ?><span class="badge">v<?= h(ltrim($f['version'], 'vV')) ?></span><?php endif; ?></span>
          </div>
          <span class="t"><?= h($label) ?></span>
          <span class="muted" style="font-size:13px"><?= h($g['title']) ?> · <?= h(atlas_format_size((int)$f['size'])) ?></span>
        </a>
      <?php endforeach; ?>
    </div>
    <?php endforeach; ?>
  <?php endif; ?>

  <footer>
    <?php if (in_array('igdb', $sources, true)): ?>Infos, captures et vidéos : <a href="https://www.igdb.com" rel="noopener">IGDB</a>. <?php endif; ?>
    <?php if (in_array('rawg', $sources, true)): ?>Infos, captures et vidéos : <a href="https://rawg.io" rel="noopener">RAWG</a>. <?php endif; ?>
    Géode <?= h(ATLAS_VERSION) ?>
  </footer>
</div>
<script>
(function(){
  var q=document.getElementById('q'),panes=[].slice.call(document.querySelectorAll('[data-pane]')),tabs=[].slice.call(document.querySelectorAll('[data-tab]')),nm=document.getElementById('nometa'),tab='games',onlyNoMeta=false;
  function apply(){
    var v=q.value.trim().toLowerCase();
    panes.forEach(function(p){
      p.hidden=p.dataset.pane!==tab;
      [].forEach.call(p.querySelectorAll('.card'),function(c){
        var ok=c.dataset.t.indexOf(v)!==-1&&(!onlyNoMeta||c.dataset.nometa==='1');
        c.style.display=ok?'':'none';
      });
      [].forEach.call(p.querySelectorAll('.dgroup'),function(g){
        var byTitle=g.dataset.t.indexOf(v)!==-1,any=false;
        [].forEach.call(g.querySelectorAll('.drow'),function(r){var ok=byTitle||r.dataset.t.indexOf(v)!==-1;r.style.display=ok?'':'none';any=any||ok});
        g.style.display=(any&&(!onlyNoMeta||g.dataset.nometa==='1'))?'':'none';
        if(v!==''&&any&&!byTitle)g.open=true;
        if(v==='')g.open=false;
      });
    });
  }
  q.addEventListener('input',apply);
  tabs.forEach(function(b){b.addEventListener('click',function(){tab=b.dataset.tab;tabs.forEach(function(x){x.setAttribute('aria-pressed',x===b?'true':'false')});apply()})});
  nm.addEventListener('click',function(){onlyNoMeta=!onlyNoMeta;nm.setAttribute('aria-pressed',onlyNoMeta?'true':'false');apply()});
})();
</script>
<script src="assets/pwa.js"></script>
</body>
</html>
