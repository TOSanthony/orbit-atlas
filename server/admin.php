<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

Auth::start();
atlas_ensure_dirs();
$cfg = atlas_config();
$msg = '';
$err = '';
$writable = is_writable(ATLAS_DATA);

function page_head(string $title, string $csrf = ''): void
{
    header('Content-Type: text/html; charset=utf-8');
    echo '<!doctype html><html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
        . '<title>' . h($title) . '</title><link rel="stylesheet" href="assets/style.css">' . atlas_pwa_head() . '</head><body data-csrf="' . h($csrf) . '"><div class="wrap">';
}

function page_foot(string $script = ''): void
{
    echo '</div>' . $script . '</body></html>';
}

$method = $_SERVER['REQUEST_METHOD'] ?? 'GET';

// 1) Première visite : choix du mot de passe administrateur
if (!Auth::isSetup($cfg)) {
    if ($method === 'POST') {
        $p1 = (string)($_POST['p1'] ?? '');
        $p2 = (string)($_POST['p2'] ?? '');
        if (!Auth::verifyCsrf($_POST['csrf'] ?? null)) {
            $err = 'Session expirée, recharge la page.';
        } elseif (strlen($p1) < 8) {
            $err = 'Le mot de passe doit faire au moins 8 caractères.';
        } elseif ($p1 !== $p2) {
            $err = 'Les deux mots de passe ne correspondent pas.';
        } elseif (!$writable) {
            $err = 'Le dossier data/ n\'est pas accessible en écriture pour PHP.';
        } else {
            $cfg['admin_hash'] = password_hash($p1, PASSWORD_DEFAULT);
            atlas_config_save($cfg);
            Auth::login($cfg, $p1);
            header('Location: admin.php');
            exit;
        }
    }
    page_head('Géode · première configuration', Auth::csrf());
    echo '<div class="glass login"><h1>Bienvenue</h1><p class="muted">Choisis le mot de passe de l\'administration.</p>';
    if ($err) echo '<div class="msg err">' . h($err) . '</div>';
    if (!$writable) echo '<div class="msg err">PHP ne peut pas écrire dans <code>' . h(ATLAS_DATA) . '</code>. Donne les droits d\'écriture à l\'utilisateur du serveur web (souvent <code>http</code> sur Synology).</div>';
    echo '<form class="form" method="post"><input type="hidden" name="csrf" value="' . h(Auth::csrf()) . '">'
        . '<label>Mot de passe<input type="password" name="p1" minlength="8" required autocomplete="new-password"></label>'
        . '<label>Confirmation<input type="password" name="p2" minlength="8" required autocomplete="new-password"></label>'
        . '<button class="pill main" type="submit">Créer</button></form></div>';
    page_foot();
    exit;
}

// 2) Connexion
if (!Auth::check()) {
    if ($method === 'POST') {
        if (!Auth::verifyCsrf($_POST['csrf'] ?? null)) {
            $err = 'Session expirée, recharge la page.';
        } elseif (Auth::login($cfg, (string)($_POST['password'] ?? ''))) {
            header('Location: admin.php');
            exit;
        } else {
            $err = 'Mot de passe incorrect.';
        }
    }
    page_head('Géode · connexion', Auth::csrf());
    echo '<div class="glass login"><h1>Administration</h1>';
    if ($err) echo '<div class="msg err">' . h($err) . '</div>';
    echo '<form class="form" method="post"><input type="hidden" name="csrf" value="' . h(Auth::csrf()) . '">'
        . '<label>Mot de passe<input type="password" name="password" required autofocus autocomplete="current-password"></label>'
        . '<button class="pill main" type="submit">Se connecter</button></form>'
        . '<p><a class="muted" href="index.php">&larr; Bibliothèque</a></p></div>';
    page_foot();
    exit;
}

// 3) Tableau de bord
if ($method === 'POST') {
    if (!Auth::verifyCsrf($_POST['csrf'] ?? null)) {
        $err = 'Session expirée, recharge la page.';
    } elseif (($_POST['action'] ?? '') === 'logout') {
        Auth::logout();
        header('Location: admin.php');
        exit;
    } elseif (($_POST['action'] ?? '') === 'ytdlp_install') {
        @set_time_limit(320);
        [$okY, $txtY] = Trailer::install();
        $okY ? $msg = $txtY : $err = $txtY;
    } elseif (($_POST['action'] ?? '') === 'pot_install') {
        @set_time_limit(60);
        [$okP, $txtP] = Trailer::installPot();
        $okP ? $msg = $txtP : $err = $txtP;
    } elseif (($_POST['action'] ?? '') === 'cookies_save') {
        $ck = trim((string)($_POST['cookies'] ?? ''));
        if ($ck === '') {
            @unlink(ATLAS_DATA . '/cookies.txt');
            $msg = 'Cookies YouTube effacés.';
        } elseif (strlen($ck) > 500000) {
            $err = 'Fichier de cookies trop gros.';
        } else {
            file_put_contents(ATLAS_DATA . '/cookies.txt', $ck . "\n");
            @chmod(ATLAS_DATA . '/cookies.txt', 0600);
            $msg = 'Cookies YouTube enregistrés.';
        }
    } elseif (($_POST['action'] ?? '') === 'trending_save') {
        $cat = atlas_catalog() ?? ['games' => []];
        $known = [];
        foreach ($cat['games'] as $g) {
            if (!empty($g['title_id'])) {
                $known[(string)$g['title_id']] = true;
            }
        }
        $trend = [];
        $upErr = '';
        for ($rank = 1; $rank <= 3; $rank++) {
            $tid = atlas_safe_id((string)($_POST["trend{$rank}_game"] ?? ''));
            if ($tid === '' || !isset($known[$tid])) {
                continue;
            }
            $trend[(string)$rank] = ['titleId' => $tid];
            foreach (['hero', 'logo', 'button'] as $kind) {
                $file = $_FILES["trend{$rank}_{$kind}"] ?? null;
                if (is_array($file)) {
                    $e = atlas_trending_upload($tid, $kind, $file);
                    if ($e !== '') {
                        $upErr .= ($upErr !== '' ? ' ' : '') . "Rang {$rank} ({$kind}) : {$e}";
                    }
                }
            }
        }
        atlas_trending_save($trend);
        $msg = 'Réglages Tendances enregistrés.';
        if ($upErr !== '') {
            $err = $upErr;
        }
    } elseif (($_POST['action'] ?? '') === 'save') {
        $cfg['site_name'] = trim((string)($_POST['site_name'] ?? '')) ?: 'Géode';
        $cfg['games_dir'] = rtrim(trim((string)($_POST['games_dir'] ?? '')), '/\\');
        $prov = (string)($_POST['provider'] ?? 'none');
        $cfg['provider'] = in_array($prov, ['none', 'igdb'], true) ? $prov : 'none';
        $cfg['cache_screenshots'] = !empty($_POST['cache_screenshots']);
        foreach (['igdb_client_id', 'igdb_client_secret'] as $k) {
            if (isset($_POST[$k])) {
                $cfg[$k] = trim((string)$_POST[$k]); // le champ affiche la valeur enregistrée : vide = effacer
            }
        }
        $np = (string)($_POST['new_password'] ?? '');
        try {
            if ($np !== '') {
                if (strlen($np) < 8) {
                    throw new RuntimeException('Le nouveau mot de passe doit faire au moins 8 caractères.');
                }
                $cfg['admin_hash'] = password_hash($np, PASSWORD_DEFAULT);
            }
            atlas_config_save($cfg);
            $msg = 'Réglages enregistrés.';
        } catch (Throwable $e) {
            $err = $e->getMessage();
        }
    }
}

// Parcourir tout le dossier de jeux à chaque ouverture était lent (des milliers de PKG sur le NAS) :
// on reprend les chiffres du dernier scan, et on ne recompte qu'à la demande (?recount=1).
$count = null;
$stats = atlas_json_read(ATLAS_DATA . '/stats.json', []);
if ($cfg['games_dir'] !== '') {
    if (isset($_GET['recount'])) {
        $count = is_dir($cfg['games_dir']) ? count(Scanner::listPkgs($cfg['games_dir'])) : -1;
    } elseif (!is_dir($cfg['games_dir'])) {
        $count = -1;
    } else {
        $count = isset($stats['pkgs']) ? (int)$stats['pkgs'] : 0;
    }
}
$nGames = (int)($stats['games'] ?? 0);
$scan = Scanner::status();
$csrf = Auth::csrf();

// Section Tendances : la liste des jeux scannés pour le sélecteur, et le choix déjà enregistré.
$trendCat = atlas_catalog() ?? ['games' => []];
$trendGames = [];
foreach ($trendCat['games'] as $g) {
    if (!empty($g['title_id'])) {
        $trendGames[(string)$g['title_id']] = (string)($g['title'] ?? $g['title_id']);
    }
}
asort($trendGames, SORT_NATURAL | SORT_FLAG_CASE);
$trend = atlas_trending();

page_head('Géode · administration', $csrf);
?>
<header class="top">
  <a class="pill" href="index.php"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg>Bibliothèque</a>
  <h1>Administration</h1>
  <span class="sp"></span>
  <form method="post"><input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="logout"><button class="pill" type="submit">Se déconnecter</button></form>
</header>
<?php if ($msg): ?><div class="msg"><?= h($msg) ?></div><?php endif; ?>
<?php if ($err): ?><div class="msg err"><?= h($err) ?></div><?php endif; ?>
<?php if (!$writable): ?><div class="msg err">PHP ne peut pas écrire dans <code><?= h(ATLAS_DATA) ?></code>.</div><?php endif; ?>

<div class="alayout">
  <nav class="glass sidenav" aria-label="Sections">
    <a class="on" href="#scan">Scan</a>
    <a href="#tendances">Tendances</a>
    <a href="#reglages">Dossier et site</a>
    <a href="#sources">Sources en ligne</a>
    <a href="#securite">Sécurité</a>
  </nav>

  <div class="acol">
    <section class="glass asec" id="scan">
      <div class="rowh">
        <h2>Scan de la bibliothèque</h2>
        <span class="badge2" id="badge"><i></i><span id="badge-t">Inactif</span></span>
        <span class="sp"></span>
        <button class="pill main" id="scan-btn" type="button">Lancer le scan</button>
        <button class="pill" id="scanfull" type="button" title="Relit tous les PKG et re-télécharge les infos en ligne">Scan complet</button>
      </div>
      <p class="muted" style="margin:0">
        <?php if ($count === null): ?>Choisis d'abord un dossier de jeux plus bas.
        <?php elseif ($count < 0): ?>Dossier illisible par PHP : <code><?= h($cfg['games_dir']) ?></code> (droits ou <code>open_basedir</code>).
        <?php else: ?>Dossier lu : <code><?= h($cfg['games_dir']) ?></code><?php endif; ?>
      </p>
      <div>
        <div class="rowh" style="justify-content:space-between;margin-bottom:10px;font-size:15px"><span id="phase" role="status" style="font-weight:600">Inactif</span><span id="count" style="font-weight:700"></span></div>
        <div class="bar" aria-hidden="true"><i id="prog"></i></div>
      </div>
      <div class="stats">
        <div class="stat"><b id="st-total"><?= $count !== null && $count >= 0 ? (int)$count : 0 ?></b><span>fichiers .pkg trouvés</span></div>
        <div class="stat"><b id="st-found"><?= (int)$nGames ?></b><span>jeux regroupés</span></div>
        <div class="stat"><b id="st-err"><?= (int)($scan['errors'] ?? 0) ?></b><span>erreurs au dernier scan</span></div>
      </div>
      <pre class="log" id="log" aria-live="polite"></pre>
      <?php $logs = Scanner::logFiles(); if ($logs): ?>
      <p class="muted" style="font-size:14px">Journal complet (un fichier par scan, les 15 derniers sont gardés) :
        <?php foreach (array_slice($logs, 0, 5) as $i => $lf): ?><a href="api.php?r=log&amp;f=<?= h($lf) ?>" style="color:#fff"><?= $i === 0 ? 'dernier scan' : h(substr($lf, 5, 8)) . ' ' . h(substr($lf, 14, 2)) . 'h' . h(substr($lf, 16, 2)) ?></a><?= $i < min(4, count($logs) - 1) ? ' · ' : '' ?><?php endforeach; ?></p>
      <?php endif; ?>
    </section>

    <div style="min-width:0;display:flex;flex-direction:column;gap:24px">
    <section class="glass asec" id="trailers">
      <h2>Bandes-annonces (yt-dlp)</h2>
      <p class="muted" style="margin:0">Le serveur télécharge la bande-annonce avec yt-dlp et l'envoie à la PS5 pendant qu'elle arrive. Un seul fichier est gardé : il est remplacé à chaque nouvelle vidéo.</p>
      <?php $ytv = Trailer::version(); ?>
      <div class="status" style="align-self:flex-start"><i></i><?= $ytv !== '' ? 'yt-dlp ' . h(substr($ytv, 0, 40)) . ' installé' : 'yt-dlp non installé' ?></div>
      <form method="post" class="rowh"><input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="ytdlp_install">
        <button class="pill main" type="submit"><?= $ytv !== '' ? 'Mettre à jour yt-dlp' : 'Installer yt-dlp' ?></button>
        <span class="muted" style="font-size:14px">Télécharge le binaire depuis GitHub (peut prendre une minute).</span></form>
      <?php $potv = Trailer::potVersion(); ?>
      <div class="status" style="align-self:flex-start"><i></i><?= $potv !== '' ? 'bgutil-pot ' . h(substr($potv, 0, 40)) . ' installé' : 'Jeton PO (bgutil-pot) non installé' ?></div>
      <form method="post" class="rowh"><input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="pot_install">
        <button class="pill" type="submit"><?= $potv !== '' ? 'Mettre à jour le jeton PO' : 'Installer le jeton PO' ?></button>
        <span class="muted" style="font-size:14px">Aide yt-dlp à passer pour un client authentifié plutôt qu'un robot auprès de YouTube ; démarré automatiquement avec chaque bande-annonce.</span></form>
      <form method="post" style="display:flex;flex-direction:column;gap:10px"><input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="cookies_save">
        <label class="field">Cookies YouTube (facultatif, format Netscape cookies.txt)
          <textarea name="cookies" rows="4" placeholder="À coller seulement si YouTube bloque aussi ce serveur"><?= is_file(ATLAS_DATA . '/cookies.txt') ? '' : '' ?></textarea>
          <small><?= is_file(ATLAS_DATA . '/cookies.txt') ? 'Des cookies sont enregistrés (le contenu n\'est pas réaffiché). Envoie vide pour les effacer.' : 'Aucun cookie enregistré.' ?></small></label>
        <div><button class="pill" type="submit">Enregistrer les cookies</button></div></form>
    </section>

    <section class="glass asec" id="tendances">
      <h2>Tendances</h2>
      <p class="muted" style="margin:0">Choisis jusqu'à 3 jeux à mettre en avant sur l'accueil de la vitrine, avec une image de fond, un logo et un fond de bouton propres à chacun. Un rang laissé sur « Aucun » retire ce jeu des Tendances.</p>
      <?php if (!$trendGames): ?>
        <p class="muted" style="margin:0">Lance d'abord un scan de la bibliothèque : il n'y a pas encore de jeu à choisir.</p>
      <?php else: ?>
      <form method="post" enctype="multipart/form-data" style="display:flex;flex-direction:column;gap:18px">
        <input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="trending_save">
        <?php for ($rank = 1; $rank <= 3; $rank++):
            $cur = (string)($trend[(string)$rank]['titleId'] ?? ''); ?>
        <div class="grid2" style="align-items:end;border-top:1px solid rgba(255,255,255,.08);padding-top:14px">
          <label class="field">Rang <?= $rank ?>
            <select name="trend<?= $rank ?>_game">
              <option value="">— Aucun —</option>
              <?php foreach ($trendGames as $tid => $title): ?>
                <option value="<?= h($tid) ?>" <?= $cur === $tid ? 'selected' : '' ?>><?= h($title) ?> (<?= h($tid) ?>)</option>
              <?php endforeach; ?>
            </select>
          </label>
          <div class="grid2" style="gap:10px">
            <?php foreach (['hero' => 'Fond (hero)', 'logo' => 'Logo', 'button' => 'Fond du bouton'] as $kind => $label): ?>
            <label class="field" style="font-size:13px"><?= h($label) ?>
              <input type="file" name="trend<?= $rank ?>_<?= $kind ?>" accept="image/png,image/jpeg,image/webp">
              <small><?= ($cur !== '' && is_file(atlas_trending_image($cur, $kind))) ? 'Image déjà enregistrée. Envoie un fichier pour la remplacer.' : 'Aucune image.' ?></small>
            </label>
            <?php endforeach; ?>
          </div>
        </div>
        <?php endfor; ?>
        <div><button class="pill main" type="submit">Enregistrer les Tendances</button></div>
      </form>
      <?php endif; ?>
    </section>

    <form method="post" style="min-width:0;display:flex;flex-direction:column;gap:24px">
      <input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="save">

      <section class="glass asec" id="reglages">
        <h2>Dossier et site</h2>
        <div class="grid2">
          <label class="field">Nom du site<input name="site_name" value="<?= h($cfg['site_name']) ?>"></label>
          <label class="field">Dossier des jeux (chemin sur le serveur)
            <input name="games_dir" value="<?= h($cfg['games_dir']) ?>" placeholder="/volume1/games">
            <small>Les sous-dossiers sont parcourus. PHP doit pouvoir lire ce dossier.</small>
          </label>
        </div>
        <?php if ($count !== null && $count >= 0): ?><div class="status" style="align-self:flex-start"><i></i>Dossier lisible · <?= (int)$count ?> fichier(s) .pkg<?= isset($_GET['recount']) ? '' : ' au dernier scan' ?> · <a href="admin.php?recount=1" style="color:#fff">recompter</a></div><?php endif; ?>
      </section>

      <section class="glass asec" id="sources">
        <h2>Sources en ligne</h2>
        <p class="muted" style="margin:0">Captures, vidéos et infos texte. La jaquette et les fonds viennent toujours du PKG.</p>
        <div class="seg" role="radiogroup" aria-label="Source">
          <?php foreach (['none' => 'Aucune', 'igdb' => 'IGDB'] as $v => $label): ?>
            <input type="radio" name="provider" id="p-<?= $v ?>" value="<?= $v ?>" <?= $cfg['provider'] === $v ? 'checked' : '' ?>><label for="p-<?= $v ?>"><?= $label ?></label>
          <?php endforeach; ?>
        </div>
        <div class="grid2">
          <label class="field">IGDB · Client ID<input name="igdb_client_id" autocomplete="off" value="<?= h($cfg['igdb_client_id']) ?>" placeholder="non renseignée"></label>
          <label class="field">IGDB · Client Secret<input type="password" name="igdb_client_secret" autocomplete="off" value="<?= h($cfg['igdb_client_secret']) ?>" placeholder="non renseignée"></label>
        </div>
        <label class="check"><input type="checkbox" name="cache_screenshots" value="1" <?= $cfg['cache_screenshots'] ? 'checked' : '' ?>>Copier les captures sur le serveur (plus rapide sur la PS5, prend de la place)</label>
      </section>

      <section class="glass asec" id="securite">
        <h2>Sécurité</h2>
        <label class="field" style="max-width:420px">Nouveau mot de passe administrateur<input type="password" name="new_password" autocomplete="new-password" placeholder="laisser vide pour ne pas changer"></label>
        <p class="muted" style="margin:0;font-size:13px">La bibliothèque est ouverte sur ton réseau local. Seule cette page demande un mot de passe.</p>
      </section>

      <div class="rowh">
        <button class="pill main big" type="submit">Enregistrer les réglages</button>
        <span class="muted" style="font-size:14px">Les changements s'appliquent au prochain scan.</span>
      </div>
    </form>
    </div>
  </div>
</div>
<script src="assets/admin.js"></script>
<?php page_foot(); ?>
