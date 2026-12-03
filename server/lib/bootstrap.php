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

/**
 * Le fond d'un jeu : pic1 (le fond du jeu), sinon pic0, mais seulement une image en largeur : une pochette carrée
 * (icon0 rangée à la place) ne fait pas un fond. Chaîne vide quand il n'y en a pas.
 */
function atlas_bg_file(string $dir): string
{
    foreach (['pic1.png', 'pic0.png'] as $name) {
        $f = $dir . '/' . $name;
        if (!is_file($f)) {
            continue;
        }
        $size = @getimagesize($f);
        if ($size && $size[1] > 0 && $size[0] / $size[1] >= 1.4) {
            return $f;
        }
    }
    return '';
}

/**
 * Une version légère d'une image pour la console : fond en JPEG de 1920 px au plus, icône en PNG de 512 px au plus.
 * Elle est faite une fois, à côté de l'original, et resservie ensuite ; sans GD, ou si l'image ne se lit pas, c'est l'original.
 */
function atlas_derived(string $src, string $kind): string
{
    if (!function_exists('imagecreatefromstring') || !is_file($src)) {
        return $src;
    }
    $dir = dirname($src);
    $dest = $dir . ($kind === 'bg' ? '/bg-' . basename($src, '.png') . '.jpg' : '/icon-512.png');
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

function atlas_catalog(): ?array
{
    $c = atlas_json_read(ATLAS_DATA . '/catalog.json');
    return is_array($c) ? $c : null;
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
