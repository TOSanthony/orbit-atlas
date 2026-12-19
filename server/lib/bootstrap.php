<?php
declare(strict_types=1);

const ATLAS_VERSION = '0.1.0';
define('ATLAS_ROOT', dirname(__DIR__));
define('ATLAS_DATA', rtrim(getenv('ATLAS_DATA') ?: ATLAS_ROOT . '/data', '/'));

foreach (['Sfo', 'Dds', 'PkgReader', 'Trailer', 'Http', 'Igdb', 'Rawg', 'Scanner', 'Auth'] as $c) {
    require_once __DIR__ . '/' . $c . '.php';
}

function atlas_defaults(): array
{
    return [
        'site_name' => 'Géode',
        'games_dir' => '',
        'provider' => 'none', // none | igdb | rawg
        'igdb_client_id' => '',
        'igdb_client_secret' => '',
        'rawg_key' => '',
        'cache_screenshots' => false,
        'admin_hash' => '',
    ];
}

function atlas_ensure_dirs(): void
{
    foreach ([ATLAS_DATA, ATLAS_DATA . '/cache', ATLAS_DATA . '/cache/meta', ATLAS_DATA . '/media'] as $d) {
        if (!is_dir($d)) {
            @mkdir($d, 0775, true);
        }
    }
    atlas_media_flatten();
}

function atlas_config(): array
{
    $f = ATLAS_DATA . '/config.php';
    $cfg = [];
    if (is_file($f)) {
        $v = include $f;
        if (is_array($v)) {
            $cfg = $v;
        }
    }
    return array_replace(atlas_defaults(), $cfg);
}

function atlas_config_save(array $cfg): void
{
    atlas_ensure_dirs();
    $f = ATLAS_DATA . '/config.php';
    $tmp = $f . '.tmp';
    if (file_put_contents($tmp, "<?php\nreturn " . var_export($cfg, true) . ";\n", LOCK_EX) === false) {
        throw new RuntimeException('Impossible d\'écrire dans ' . ATLAS_DATA . ' (droits du dossier data/).');
    }
    @chmod($tmp, 0640);
    rename($tmp, $f);
    if (function_exists('opcache_invalidate')) {
        @opcache_invalidate($f, true);
    }
}

function atlas_json_read(string $file, $default = null)
{
    if (!is_file($file)) {
        return $default;
    }
    $raw = @file_get_contents($file);
    if ($raw === false) {
        return $default;
    }
    $v = json_decode($raw, true);
    return $v === null ? $default : $v;
}

function atlas_json_write(string $file, $data): void
{
    $tmp = $file . '.tmp';
    file_put_contents($tmp, json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_PRETTY_PRINT), LOCK_EX);
    rename($tmp, $file);
}

function h(?string $s): string
{
    return htmlspecialchars((string)$s, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

function atlas_safe_id(string $s): string
{
    return preg_replace('/[^A-Za-z0-9_\-]/', '', $s) ?? '';
}

/** Une image d'un jeu, à plat dans data/media : <ID>_cover.png, <ID>_hero.png, <ID>_shot1.jpg, <ID>_vid1.jpg. */
function atlas_media(string $tid, string $name): string
{
    return ATLAS_DATA . '/media/' . atlas_safe_id($tid) . '_' . $name;
}

/** Une image en largeur (fond), pas une pochette carrée. */
function atlas_is_wide(string $file): bool
{
    $size = is_file($file) ? @getimagesize($file) : false;
    return $size && $size[1] > 0 && $size[0] / $size[1] >= 1.4;
}

/** Le fond d'un jeu (<ID>_hero.png) quand il existe et qu'il est en largeur ; chaîne vide sinon. */
function atlas_bg_file(string $tid): string
{
    $f = atlas_media($tid, 'hero.png');
    return atlas_is_wide($f) ? $f : '';
}

/**
 * Une version légère d'une image pour la console : fond en JPEG de 1920 px au plus (<ID>_hero-1920.jpg), icône en PNG
 * de 512 px au plus (<ID>_cover-512.png). Faite une fois, à côté de l'original, puis resservie ; sans GD, ou si
 * l'image ne se lit pas, c'est l'original.
 */
function atlas_derived(string $src, string $kind): string
{
    if (!function_exists('imagecreatefromstring') || !is_file($src)) {
        return $src;
    }
    $dest = $kind === 'bg' ? preg_replace('/\.png$/', '-1920.jpg', $src) : preg_replace('/\.png$/', '-512.png', $src);
    if ($dest === null || $dest === $src) {
        return $src;
    }
    if (is_file($dest) && filemtime($dest) >= filemtime($src)) {
        return $dest;
    }
    $bytes = @file_get_contents($src);
    $im = $bytes === false ? false : @imagecreatefromstring($bytes);
    if ($im === false) {
        return $src;
    }
    $w = imagesx($im);
    $h = imagesy($im);
    $max = $kind === 'bg' ? 1920 : 512;
    $scale = min(1.0, $max / max($w, $h));
    $nw = max(1, (int)round($w * $scale));
    $nh = max(1, (int)round($h * $scale));
    $out = imagecreatetruecolor($nw, $nh);
    if ($kind === 'bg') {
        imagefill($out, 0, 0, imagecolorallocate($out, 0, 0, 0));
    } else {
        imagealphablending($out, false);
        imagesavealpha($out, true);
        imagefill($out, 0, 0, imagecolorallocatealpha($out, 0, 0, 0, 127));
    }
    imagecopyresampled($out, $im, 0, 0, 0, 0, $nw, $nh, $w, $h);
    $tmp = $dest . '.' . getmypid() . '.tmp';
    $ok = $kind === 'bg' ? imagejpeg($out, $tmp, 82) : imagepng($out, $tmp, 6);
    imagedestroy($im);
    imagedestroy($out);
    if (!$ok || !@rename($tmp, $dest)) {
        @unlink($tmp);
        return $src;
    }
    return $dest;
}

/**
 * Une seule fois : l'ancien rangement (un dossier par jeu : <ID>/icon0.png, pic0.png, pic1.png, shotN.jpg) passe à
 * plat. icon0 devient <ID>_cover.png, le fond (pic1 sinon pic0, en largeur) <ID>_hero.png ; les versions légères
 * sont refaites à la demande.
 */
function atlas_media_flatten(): void
{
    $root = ATLAS_DATA . '/media';
    $marker = $root . '/.flat';
    if (is_file($marker) || !is_dir($root)) {
        return;
    }
    $lock = @fopen($root . '/.flat.lock', 'c');
    if (!$lock || !flock($lock, LOCK_EX | LOCK_NB)) {
        return; // un autre appel s'en charge
    }
    foreach (glob($root . '/*', GLOB_ONLYDIR) ?: [] as $dir) {
        $tid = basename($dir);
        if (atlas_safe_id($tid) !== $tid) {
            continue;
        }
        if (is_file($dir . '/icon0.png') && !is_file(atlas_media($tid, 'cover.png'))) {
            @rename($dir . '/icon0.png', atlas_media($tid, 'cover.png'));
        }
        foreach (['pic1.png', 'pic0.png'] as $name) {
            if (atlas_is_wide($dir . '/' . $name)) {
                if (!is_file(atlas_media($tid, 'hero.png'))) {
                    @rename($dir . '/' . $name, atlas_media($tid, 'hero.png'));
                }
                break;
            }
        }
        foreach (glob($dir . '/{shot,vid}[0-9]*.jpg', GLOB_BRACE) ?: [] as $f) {
            if (!is_file(atlas_media($tid, basename($f)))) {
                @rename($f, atlas_media($tid, basename($f)));
            }
        }
        foreach (glob($dir . '/*') ?: [] as $f) {
            @unlink($f); // le reste : pochettes carrées rangées en fond, versions légères
        }
        @rmdir($dir);
    }
    @touch($marker);
    flock($lock, LOCK_UN);
    fclose($lock);
}

/**
 * Classe un jeu dans les Collections fixes de la vitrine PS5 (co-operative, lego, open-world,
 * superheroes, survival-horror — images embarquées dans l'app, voir vitrine_art.hpp), à partir
 * des métadonnées IGDB du jeu (franchises/keywords/themes/genres/modes). Un jeu peut appartenir
 * à plusieurs collections ou à aucune.
 */
function atlas_collections_of(array $meta): array
{
    $norm = static function (array $names): string {
        return ' ' . strtolower(implode(' | ', $names)) . ' ';
    };
    $franchises = $norm($meta['franchises'] ?? []);
    $keywords = $norm($meta['keywords'] ?? []);
    $themes = $norm($meta['themes'] ?? []);
    $genres = $norm($meta['genres'] ?? []);
    $modes = $norm($meta['modes'] ?? []);
    $has = static fn(string $haystack, string $needle): bool => str_contains($haystack, $needle);

    $out = [];
    if ($has($franchises, 'lego')) {
        $out[] = 'lego';
    }
    if ($has($franchises, 'marvel') || $has($franchises, 'batman') || $has($franchises, 'spider-man')
        || $has($franchises, 'x-men') || $has($franchises, 'justice league') || $has($franchises, 'dc')
        || $has($keywords, 'superhero') || $has($keywords, 'super hero') || $has($keywords, 'super-hero')) {
        $out[] = 'superheroes';
    }
    if ($has($themes, 'open world')) {
        $out[] = 'open-world';
    }
    if ($has($genres, 'horror') || $has($themes, 'horror') || $has($themes, 'survival')) {
        $out[] = 'survival-horror';
    }
    if ($has($modes, 'co-operative') || $has($modes, 'cooperative')) {
        $out[] = 'co-operative';
    }
    return $out;
}

function atlas_catalog(): ?array
{
    $c = atlas_json_read(ATLAS_DATA . '/catalog.json');
    return is_array($c) ? $c : null;
}

/** Les 3 jeux choisis pour la ligne Tendances de la vitrine PS5 : ["1" => ["titleId" => ...], "2" => ..., "3" => ...],
 * une entrée manquante ou valant null pour un rang non choisi. */
function atlas_trending(): array
{
    $t = atlas_json_read(ATLAS_DATA . '/trending.json', []);
    return is_array($t) ? $t : [];
}

function atlas_trending_save(array $t): void
{
    atlas_json_write(ATLAS_DATA . '/trending.json', $t);
}

/** Les 3 images personnalisées d'un jeu Tendances : hero (fond), logo (titre en image) et button (fond du
 * bouton), enregistrées à part des pochettes/fonds habituels du jeu. */
function atlas_trending_image(string $titleId, string $kind): string
{
    return atlas_media($titleId, 'trending-' . $kind . '.png');
}

/**
 * Enregistre une image envoyée par l'admin (hero/logo/button) pour un jeu Tendances : revalide que c'est bien
 * une image avec GD et la réenregistre toujours en PNG (avec transparence conservée), quel que soit le format
 * d'origine — jamais le fichier envoyé tel quel. Renvoie '' si tout s'est bien passé, un message sinon.
 */
function atlas_trending_upload(string $titleId, string $kind, array $file): string
{
    if (($file['error'] ?? UPLOAD_ERR_NO_FILE) === UPLOAD_ERR_NO_FILE) {
        return '';
    }
    if ($file['error'] !== UPLOAD_ERR_OK) {
        return 'Envoi du fichier échoué (code ' . (int)$file['error'] . ').';
    }
    if (!function_exists('imagecreatefromstring')) {
        return 'PHP ne peut pas lire les images ici (extension GD manquante).';
    }
    $bytes = @file_get_contents($file['tmp_name']);
    $im = $bytes === false ? false : @imagecreatefromstring($bytes);
    if ($im === false) {
        return 'Fichier image invalide ou illisible.';
    }
    imagealphablending($im, false);
    imagesavealpha($im, true);
    $dest = atlas_trending_image($titleId, $kind);
    @mkdir(dirname($dest), 0775, true);
    $tmp = $dest . '.' . getmypid() . '.tmp';
    $ok = imagepng($im, $tmp, 6);
    imagedestroy($im);
    if (!$ok || !@rename($tmp, $dest)) {
        @unlink($tmp);
        return 'Impossible d\'enregistrer l\'image (droits du dossier data/media).';
    }
    return '';
}

function atlas_format_size(int $b): string
{
    if ($b >= 1073741824) {
        return number_format($b / 1073741824, 1, ',', ' ') . ' Go';
    }
    if ($b >= 1048576) {
        return number_format($b / 1048576, 0, ',', ' ') . ' Mo';
    }
    return number_format($b / 1024, 0, ',', ' ') . ' Ko';
}

function atlas_platform(string $titleId): string
{
    if (str_starts_with($titleId, 'CUSA')) {
        return 'PS4';
    }
    if (str_starts_with($titleId, 'PPSA')) {
        return 'PS5';
    }
    return '';
}

function atlas_logo_svg(int $size = 36): string
{
    return '<svg width="' . $size . '" height="' . $size . '" viewBox="0 0 34 34" fill="none" aria-hidden="true"><circle cx="17" cy="17" r="6" fill="#fff"/><ellipse cx="17" cy="17" rx="15" ry="6" stroke="#2ee6c5" stroke-width="2" transform="rotate(-25 17 17)"/></svg>';
}

/** Balises <head> pour installer le site comme une application (manifeste, icônes, thème). */
function atlas_pwa_head(): string
{
    return '<link rel="manifest" href="manifest.php"><meta name="theme-color" content="#0b0e17">'
        . '<link rel="icon" type="image/png" sizes="32x32" href="icons/favicon-32.png">'
        . '<link rel="apple-touch-icon" href="icons/apple-touch-icon.png">'
        . '<meta name="apple-mobile-web-app-capable" content="yes"><meta name="mobile-web-app-capable" content="yes">'
        . '<meta name="apple-mobile-web-app-title" content="Géode">';
}
