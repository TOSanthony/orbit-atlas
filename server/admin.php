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
        . '<title>' . h($title) . '</title><link rel="stylesheet" href="assets/style.css"></head><body data-csrf="' . h($csrf) . '"><div class="wrap">';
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
    page_head('Orbit Atlas · première configuration', Auth::csrf());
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
    page_head('Orbit Atlas · connexion', Auth::csrf());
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
    } elseif (($_POST['action'] ?? '') === 'save') {
        $cfg['site_name'] = trim((string)($_POST['site_name'] ?? '')) ?: 'Orbit Atlas';
        $cfg['games_dir'] = rtrim(trim((string)($_POST['games_dir'] ?? '')), '/\\');
        $prov = (string)($_POST['provider'] ?? 'none');
        $cfg['provider'] = in_array($prov, ['none', 'igdb', 'rawg'], true) ? $prov : 'none';
        $cfg['cache_screenshots'] = !empty($_POST['cache_screenshots']);
        foreach (['igdb_client_id', 'igdb_client_secret', 'rawg_key'] as $k) {
            $v = trim((string)($_POST[$k] ?? ''));
            if ($v !== '') {
                $cfg[$k] = $v; // vide = on garde la valeur enregistrée
            }
        }
        foreach (['igdb_client_id', 'igdb_client_secret', 'rawg_key'] as $k) {
            if (!empty($_POST['clear_' . $k])) {
                $cfg[$k] = '';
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

$count = null;
if ($cfg['games_dir'] !== '') {
    $count = is_dir($cfg['games_dir']) ? count(Scanner::listPkgs($cfg['games_dir'])) : -1;
}
$mask = fn(string $v): string => $v === '' ? 'non renseignée' : 'enregistrée (laisser vide pour la garder)';
$csrf = Auth::csrf();

page_head('Orbit Atlas · administration', $csrf);
?>
<header class="top">
  <a class="logo" href="index.php">&larr; BIBLIOTHÈQUE</a>
  <span class="sp"></span>
  <form method="post"><input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="logout"><button class="pill" type="submit">Se déconnecter</button></form>
</header>
<h1>Administration</h1>
<?php if ($msg): ?><div class="msg"><?= h($msg) ?></div><?php endif; ?>
<?php if ($err): ?><div class="msg err"><?= h($err) ?></div><?php endif; ?>
<?php if (!$writable): ?><div class="msg err">PHP ne peut pas écrire dans <code><?= h(ATLAS_DATA) ?></code>.</div><?php endif; ?>

<section class="glass sec">
  <h2>Scan de la bibliothèque</h2>
  <p class="muted">
    <?php if ($count === null): ?>Choisis d'abord un dossier de jeux ci-dessous.
    <?php elseif ($count < 0): ?>Dossier illisible par PHP : <code><?= h($cfg['games_dir']) ?></code> (droits ou <code>open_basedir</code>).
    <?php else: ?><?= (int)$count ?> fichier(s) .pkg dans <code><?= h($cfg['games_dir']) ?></code>.<?php endif; ?>
  </p>
  <p style="display:flex;gap:12px;flex-wrap:wrap">
    <button class="pill main" id="scan" type="button">Lancer le scan</button>
    <button class="pill" id="scanfull" type="button" title="Relit tous les PKG et re-télécharge les infos en ligne">Scan complet</button>
  </p>
  <div class="bar" aria-hidden="true"><i id="prog"></i></div>
  <p class="muted" id="phase" role="status">Inactif</p>
  <pre class="log" id="log" aria-live="polite"></pre>
</section>

<section class="glass sec">
  <h2>Réglages</h2>
  <form class="form" method="post">
    <input type="hidden" name="csrf" value="<?= h($csrf) ?>"><input type="hidden" name="action" value="save">
    <div class="row2">
      <label>Nom du site<input name="site_name" value="<?= h($cfg['site_name']) ?>"></label>
      <label>Dossier des jeux (chemin sur le serveur)
        <input name="games_dir" value="<?= h($cfg['games_dir']) ?>" placeholder="/volume1/games">
        <small>Les sous-dossiers sont parcourus. PHP doit pouvoir lire ce dossier.</small>
      </label>
    </div>
    <label>Source des captures et vidéos
      <select name="provider">
        <option value="none" <?= $cfg['provider'] === 'none' ? 'selected' : '' ?>>Aucune (PKG seulement)</option>
        <option value="igdb" <?= $cfg['provider'] === 'igdb' ? 'selected' : '' ?>>IGDB (Twitch)</option>
        <option value="rawg" <?= $cfg['provider'] === 'rawg' ? 'selected' : '' ?>>RAWG</option>
      </select>
    </label>
    <div class="row2">
      <label>IGDB · Client ID<input name="igdb_client_id" autocomplete="off" placeholder="<?= h($mask($cfg['igdb_client_id'])) ?>"></label>
      <label>IGDB · Client Secret<input type="password" name="igdb_client_secret" autocomplete="off" placeholder="<?= h($mask($cfg['igdb_client_secret'])) ?>"></label>
    </div>
    <label>RAWG · clé API<input type="password" name="rawg_key" autocomplete="off" placeholder="<?= h($mask($cfg['rawg_key'])) ?>"></label>
    <label style="display:flex;gap:10px;align-items:center;font-weight:500"><input style="width:auto;min-height:0" type="checkbox" name="cache_screenshots" value="1" <?= $cfg['cache_screenshots'] ? 'checked' : '' ?>> Copier les captures sur le serveur (plus rapide sur la PS5, prend de la place)</label>
    <label>Nouveau mot de passe administrateur<input type="password" name="new_password" autocomplete="new-password" placeholder="laisser vide pour ne pas changer"></label>
    <div><button class="pill main" type="submit">Enregistrer</button></div>
  </form>
</section>
<script src="assets/admin.js"></script>
<?php page_foot(); ?>
