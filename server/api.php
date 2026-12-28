<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';

function api_json(array $data, int $code = 200): never
{
    http_response_code($code);
    header('Content-Type: application/json; charset=utf-8');
    header('Cache-Control: no-store');
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

function api_serve(string $path, string $name, string $mime): never
{
    $size = (int)filesize($path);
    $start = 0;
    $end = max(0, $size - 1);
    $status = 200;
    header('Accept-Ranges: bytes');
    /* The console's downloader needs a plain Content-Length: no compression, no chunked re-encoding. */
    @ini_set('zlib.output_compression', '0');
    if (function_exists('apache_setenv')) {
        @apache_setenv('no-gzip', '1');
    }
    header('Content-Encoding: identity');
    header('X-Accel-Buffering: no');
    if (isset($_SERVER['HTTP_RANGE']) && preg_match('/bytes=(\d*)-(\d*)/', $_SERVER['HTTP_RANGE'], $m)) {
        if ($m[1] === '' && $m[2] !== '') {
            $start = max(0, $size - (int)$m[2]);
        } else {
            $start = (int)$m[1];
            if ($m[2] !== '') {
                $end = min((int)$m[2], $size - 1);
            }
        }
        if ($start > $end || $start >= $size) {
            http_response_code(416);
            header('Content-Range: bytes */' . $size);
            exit;
        }
        $status = 206;
        header("Content-Range: bytes $start-$end/$size");
    }
    http_response_code($status);
    header('Content-Type: ' . $mime);
    header('Content-Length: ' . ($size === 0 ? 0 : $end - $start + 1));
    if ($name !== '') {
        header("Content-Disposition: attachment; filename=\"" . addcslashes(preg_replace('/[^\x20-\x7E]/', '_', $name) ?? 'file.pkg', '"\\') . "\"; filename*=UTF-8''" . rawurlencode($name));
    }
    if (($_SERVER['REQUEST_METHOD'] ?? 'GET') === 'HEAD' || $size === 0) {
        exit;
    }
    while (ob_get_level() > 0) {
        ob_end_clean();
    }
    set_time_limit(0);
    $fh = fopen($path, 'rb');
    fseek($fh, $start);
    $left = $end - $start + 1;
    while ($left > 0 && !connection_aborted()) {
        $chunk = fread($fh, min(1048576, $left));
        if ($chunk === false || $chunk === '') {
            break;
        }
        echo $chunk;
        flush();
        $left -= strlen($chunk);
    }
    fclose($fh);
    exit;
}

$r = (string)($_GET['r'] ?? '');
$cfg = atlas_config();

switch ($r) {
    case 'ping':
        api_json(['ok' => true, 'name' => $cfg['site_name'], 'version' => ATLAS_VERSION, 'schema' => 1]);

    case 'catalog':
        $f = ATLAS_DATA . '/catalog.json';
        header('Content-Type: application/json; charset=utf-8');
        header('Cache-Control: no-cache');
        if (is_file($f)) {
            header('Last-Modified: ' . gmdate('D, d M Y H:i:s', (int)filemtime($f)) . ' GMT');
            readfile($f);
        } else {
            echo json_encode(['schema' => 1, 'games' => []]);
        }
        exit;

    case 'nas':
        // Index « Ma NAS » lisible par le payload d'Orbit Store (schemaVersion 1) : même catalogue,
        // avec des adresses absolues pour que l'app PS5 télécharge et affiche pochettes et fonds.
        $https = (!empty($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== 'off')
            || strtolower((string)($_SERVER['HTTP_X_FORWARDED_PROTO'] ?? '')) === 'https';
        $dir = rtrim(str_replace('\\', '/', dirname((string)($_SERVER['SCRIPT_NAME'] ?? '/api.php'))), '/');
        $base = ($https ? 'https' : 'http') . '://' . (string)($_SERVER['HTTP_HOST'] ?? 'localhost') . $dir . '/api.php';
        $cat = atlas_catalog() ?? ['games' => []];
        // Files are offered through a static link (f/<id>.pkg -> the real file): the web server itself
        // then answers ranges with a plain Content-Length, which the console's downloader needs.
        // When the link cannot be made, the PHP route below is used as before.
        $root = realpath((string)$cfg['games_dir']);
        $fileIndex = atlas_json_read(ATLAS_DATA . '/index.json', []);
        $linkDir = __DIR__ . '/f';
        if ($root && !is_dir($linkDir)) {
            @mkdir($linkDir, 0755, true);
        }
        $staticUrl = static function (string $id) use ($root, $fileIndex, $linkDir, $https, $dir): ?string {
            $rel = $fileIndex[$id] ?? null;
            $real = ($rel !== null && $root) ? realpath($root . '/' . $rel) : false;
            if (!$real || !str_starts_with($real, $root . DIRECTORY_SEPARATOR) || !is_file($real)
                || strtolower(pathinfo($real, PATHINFO_EXTENSION)) !== 'pkg' || !is_dir($linkDir)) {
                return null;
            }
            $link = $linkDir . '/' . $id . '.pkg';
            if (!is_link($link) || readlink($link) !== $real) {
                @unlink($link);
                if (!@symlink($real, $link)) {
                    return null;
                }
            }
            return ($https ? 'https' : 'http') . '://' . (string)($_SERVER['HTTP_HOST'] ?? 'localhost') . $dir . '/f/' . rawurlencode($id) . '.pkg';
        };
        $rows = [];
        foreach ($cat['games'] ?? [] as $g) {
            $tid = (string)($g['title_id'] ?? '');
            foreach ($g['files'] ?? [] as $f) {
                $kind = (string)($f['kind'] ?? 'game');
                $row = [
                    'id' => 'atlas-' . $f['id'],
                    // A DLC keeps its own title; the game's title would make every add-on look the same.
                    'title' => ($kind === 'dlc' && (string)($f['title'] ?? '') !== '') ? (string)$f['title'] : (string)($g['title'] ?? $tid),
                    'titleId' => $tid,
                    'gameId' => $tid,
                    'platform' => (($f['platform'] ?? '') ?: ($g['platform'] ?? '') ?: atlas_platform($tid)) === 'PS5' ? 'ps5' : 'ps4',
                    'filename' => (string)$f['name'],
                    'url' => $staticUrl((string)$f['id']) ?? ($base . '?r=file&id=' . rawurlencode((string)$f['id'])),
                    'sizeBytes' => (int)($f['size'] ?? 0),
                    'downloadCount' => Downloads::count((string)$f['id']),
                    'format' => 'FPKG',
                    'version' => (string)($f['version'] ?? ''),
                    'tagline' => $kind === 'dlc' ? 'DLC' : ($kind === 'patch' ? 'UPDATES' : ($kind === 'app' ? 'APPS' : '')),
                    'genre' => (string)(($g['genres'][0] ?? '')),
                    'description' => (string)($g['description'] ?? ''),
                    'publisher' => (string)(($g['publishers'][0] ?? '')),
                    'releaseDate' => (string)($g['release_date'] ?? ''),
                    'addedAt' => (string)($f['added_at'] ?? ''),
                    // Toutes les valeurs, en texte, pour la page du jeu sur la console.
                    'genres' => implode(' / ', (array)($g['genres'] ?? [])),
                    'modes' => implode(' / ', (array)($g['modes'] ?? [])),
                    'developers' => implode(', ', (array)($g['developers'] ?? [])),
                    'publishers' => implode(', ', (array)($g['publishers'] ?? [])),
                    'rating' => isset($g['rating']) ? (string)$g['rating'] : '',
                    'ageRating' => (string)($g['age_rating'] ?? ''),
                    'ageRatingDescriptors' => implode(', ', (array)($g['age_rating_descriptors'] ?? [])),
                    // Collections fixes de la vitrine (images embarquées dans l'app) : voir atlas_collections_of.
                    'collections' => implode(',', (array)($g['collections'] ?? [])),
                ];
                if (!empty($g['icon'])) {
                    $row['cover'] = $base . '?r=img&id=' . rawurlencode($tid) . '&k=icon';
                }
                if (!empty($g['age_rating_logo'])) {
                    $row['ageRatingLogo'] = $base . '?r=img&id=' . rawurlencode($tid) . '&k=agerating';
                }
                $shots = [];
                for ($n = 1, $max = min(24, count($g['screenshots'] ?? [])); $n <= $max; $n++) {
                    $shots[] = $base . '?r=img&id=' . rawurlencode($tid) . '&k=shot' . $n;
                }
                if ($shots) {
                    $row['screenshots'] = $shots;
                }
                // Bandes-annonces : le titre et une vignette (l'app PS5 lit la vidéo depuis YouTube avec l'identifiant).
                $vt = [];
                $vth = [];
                $vid = [];
                $vs = [];
                foreach (array_slice(array_values($g['videos'] ?? []), 0, 24) as $i => $v) {
                    if (empty($v['id'])) {
                        continue;
                    }
                    $vt[] = (string)($v['name'] ?? 'Vidéo');
                    // Identifiant YouTube (11 caractères) : l'app le lit dans la popup.
                    $okId = preg_match('/^[A-Za-z0-9_-]{11}$/', (string)$v['id']) === 1;
                    $vid[] = $okId ? (string)$v['id'] : '';
                    // Lecture par le NAS (yt-dlp) : YouTube refuse souvent l'adresse IP de la console.
                    $vs[] = $okId ? $base . '?r=trailer&v=' . $v['id'] : '';
                    $vth[] = $base . '?r=img&id=' . rawurlencode($tid) . '&k=vid' . ($i + 1);
                }
                if ($vt) {
                    $row['videos'] = $vt;
                    $row['videoThumbs'] = $vth;
                    $row['videoIds'] = $vid;
                    $row['videoStreams'] = $vs;
                }
                if (atlas_bg_file($tid) !== '') {
                    $row['hero'] = $base . '?r=img&id=' . rawurlencode($tid) . '&k=bg';
                }
                $rows[] = $row;
            }
        }
        api_json(['schemaVersion' => 1, 'releases' => $rows]);

    case 'status':
        $s = Scanner::status();
        if (!Auth::check()) {
            $s = ['state' => $s['state'] ?? 'idle'];
        }
        api_json($s);

    case 'log':
        // Journal complet d'un scan (administrateur seulement) : ?f=scan-AAAAMMJJ-HHMMSS.log, sinon le dernier.
        if (!Auth::check()) {
            api_json(['error' => 'Non autorisé'], 403);
        }
        $name = (string)($_GET['f'] ?? '');
        $all = Scanner::logFiles();
        if ($name === '' && $all) {
            $name = $all[0];
        }
        if (!in_array($name, $all, true)) {
            api_json(['error' => 'Aucun journal'], 404);
        }
        header('Content-Type: text/plain; charset=utf-8');
        header('Content-Disposition: attachment; filename="' . $name . '"');
        readfile(ATLAS_DATA . '/logs/' . $name);
        exit;

    case 'scan':
        if (($_SERVER['REQUEST_METHOD'] ?? '') !== 'POST') {
            api_json(['error' => 'POST requis'], 405);
        }
        if (!Auth::check() || !Auth::verifyCsrf($_POST['csrf'] ?? null)) {
            api_json(['error' => 'Non autorisé'], 403);
        }
        session_write_close();
        if (Scanner::lockIsHeld()) {
            api_json(['error' => 'Un scan est déjà en cours.'], 409);
        }
        $full = !empty($_POST['full']);
        ignore_user_abort(true);
        set_time_limit(0);
        ob_start();
        echo json_encode(['started' => true]);
        header('Content-Type: application/json');
        header('Content-Length: ' . ob_get_length());
        header('Connection: close');
        ob_end_flush();
        flush();
        if (function_exists('fastcgi_finish_request')) {
            fastcgi_finish_request();
        }
        (new Scanner($cfg))->run($full);
        exit;

    case 'trailer':
        // Bande-annonce lue à la volée : yt-dlp la télécharge dans un seul fichier (le précédent est effacé)
        // et on l'envoie à mesure qu'il grandit, sans attendre la fin.
        $v = (string)($_GET['v'] ?? '');
        if (!preg_match('/^[A-Za-z0-9_-]{11}$/', $v)) {
            http_response_code(400);
            exit;
        }
        if (session_status() === PHP_SESSION_ACTIVE) {
            session_write_close();
        }
        Trailer::stream($v, (string)($_GET['p'] ?? 'v'));
        exit;

    case 'downloaded':
        // L'app confirme ici qu'un PKG a été remis à l'installateur de la console (voir
        // orbit/direct.cpp, report_download) : un simple compteur, pas une preuve de fin de
        // téléchargement. L'id est celui d'index.json/`r=file`, sans le préfixe "atlas-" du catalogue.
        $id = atlas_safe_id((string)($_GET['id'] ?? ''));
        if ($id !== '') {
            Downloads::increment($id);
        }
        api_json(['ok' => true]);

    case 'trailer_urls':
        // Résout les adresses directes googlevideo.com (pas de téléchargement, pas de relais) :
        // le flux va alors droit du CDN de Google à la console.
        $v = (string)($_GET['v'] ?? '');
        if (!preg_match('/^[A-Za-z0-9_-]{11}$/', $v)) {
            http_response_code(400);
            exit;
        }
        [$ok, $video, $audio] = Trailer::resolveUrls($v);
        header('Content-Type: application/json');
        echo json_encode($ok ? ['ok' => true, 'video' => $video, 'audio' => $audio]
            : ['ok' => false, 'error' => $video]);
        exit;

    case 'img':
        $id = atlas_safe_id((string)($_GET['id'] ?? ''));
        $k = (string)($_GET['k'] ?? 'icon');
        $file = match (true) {
            $id === '' => '',
            $k === 'icon' => atlas_media($id, 'cover.png'),
            $k === 'bg' => atlas_bg_file($id),
            $k === 'agerating' => atlas_media($id, 'agerating.png'),
            (bool)preg_match('/^(shot|vid)[1-9][0-9]?$/', $k) => atlas_media($id, $k . '.jpg'),
            default => '',
        };
        // Capture non copiée : on la télécharge à la demande (l'app PS5 ne sait lire que ce serveur).
        if ($id !== '' && $file !== '' && !is_file($file) && preg_match('/^vid([1-9][0-9]?)$/', $k, $mm)) {
            foreach ((atlas_catalog()['games'] ?? []) as $g) {
                $vid = (string)($g['videos'][(int)$mm[1] - 1]['id'] ?? '');
                if (($g['title_id'] ?? '') === $id && preg_match('/^[A-Za-z0-9_-]{6,20}$/', $vid)) {
                    Http::download('https://i.ytimg.com/vi/' . $vid . '/hqdefault.jpg', $file);
                    break;
                }
            }
        }
        if ($id !== '' && $file !== '' && !is_file($file) && preg_match('/^shot([1-9][0-9]?)$/', $k, $mm)) {
            foreach ((atlas_catalog()['games'] ?? []) as $g) {
                $u = (string)($g['screenshots'][(int)$mm[1] - 1] ?? '');
                if (($g['title_id'] ?? '') === $id && preg_match('#^https://#i', $u)) {
                    Http::download($u, $file);
                    break;
                }
            }
        }
        if ($id === '' || $file === '' || !is_file($file)) {
            http_response_code(404);
            exit;
        }
        if ($k === 'bg' || $k === 'icon') {
            $file = atlas_derived($file, $k);
        }
        $etag = '"' . md5($file . filemtime($file)) . '"';
        header('ETag: ' . $etag);
        header('Cache-Control: public, max-age=86400');
        if (($_SERVER['HTTP_IF_NONE_MATCH'] ?? '') === $etag) {
            http_response_code(304);
            exit;
        }
        api_serve($file, '', str_ends_with($file, '.jpg') ? 'image/jpeg' : 'image/png');

    case 'file':
        $id = atlas_safe_id((string)($_GET['id'] ?? ''));
        $index = atlas_json_read(ATLAS_DATA . '/index.json', []);
        $rel = $index[$id] ?? null;
        $root = realpath((string)$cfg['games_dir']);
        $path = ($rel !== null && $root) ? realpath($root . '/' . $rel) : false;
        if (!$path || !str_starts_with($path, $root . DIRECTORY_SEPARATOR) || !is_file($path) || strtolower(pathinfo($path, PATHINFO_EXTENSION)) !== 'pkg') {
            http_response_code(404);
            exit('Fichier introuvable');
        }
        session_write_close();
        api_serve($path, basename($path), 'application/octet-stream');

    case 'app':
        /* Géode's own update: the release package from GitHub, kept here and served over plain http
           (the console's installer cannot read GitHub's https). */
        $tag = (string)($_GET['tag'] ?? '');
        if (!preg_match('/^v[0-9][0-9.\-]{3,30}$/', $tag)) {
            http_response_code(400);
            exit('Version invalide');
        }
        $dir = ATLAS_DATA . '/app';
        if (!is_dir($dir)) {
            @mkdir($dir, 0775, true);
        }
        $file = "$dir/Geode-$tag.pkg";
        session_write_close();
        set_time_limit(0);
        if (!is_file($file) || filesize($file) < 4096) {
            $lock = fopen("$dir/.lock", 'c');
            flock($lock, LOCK_EX);
            if (!is_file($file) || filesize($file) < 4096) {
                $ctx = stream_context_create(['http' => ['timeout' => 600, 'follow_location' => 1, 'max_redirects' => 5, 'header' => "User-Agent: Geode\r\n"]]);
                $src = @fopen("https://github.com/TOSanthony/orbit-atlas/releases/download/$tag/Geode-$tag.pkg", 'rb', false, $ctx);
                $ok = false;
                if ($src) {
                    $dst = fopen("$file.part", 'wb');
                    $ok = stream_copy_to_stream($src, $dst) > 4096;
                    fclose($dst);
                    fclose($src);
                }
                if ($ok) {
                    rename("$file.part", $file);
                    foreach (glob("$dir/Geode-*.pkg") ?: [] as $old) {
                        if ($old !== $file) {
                            @unlink($old);
                        }
                    }
                } else {
                    @unlink("$file.part");
                }
            }
            flock($lock, LOCK_UN);
            fclose($lock);
        }
        if (!is_file($file)) {
            http_response_code(502);
            exit('Téléchargement impossible');
        }
        if (!empty($_GET['prepare'])) {
            /* The app asks for the package to be here, and for a static link to it, before it hands
               the address to the console: every game install that has ever succeeded on real hardware
               went through a static f/<id>.pkg link (a plain symlink the web server itself answers,
               with real Content-Length and range support) rather than through this PHP route streaming
               the bytes - the console's own installer has only ever been seen to accept that form. */
            $https = (!empty($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== 'off')
                || strtolower((string)($_SERVER['HTTP_X_FORWARDED_PROTO'] ?? '')) === 'https';
            $dir2 = rtrim(str_replace('\\', '/', dirname((string)($_SERVER['SCRIPT_NAME'] ?? '/api.php'))), '/');
            $linkDir = __DIR__ . '/f';
            if (!is_dir($linkDir)) {
                @mkdir($linkDir, 0755, true);
            }
            $linkId = 'geode-' . preg_replace('/[^a-z0-9.\-]/', '', $tag);
            $link = "$linkDir/$linkId.pkg";
            $real = realpath($file);
            $url = null;
            if ($real && (is_link($link) ? readlink($link) === $real : @symlink($real, $link))) {
                $url = ($https ? 'https' : 'http') . '://' . (string)($_SERVER['HTTP_HOST'] ?? 'localhost')
                    . $dir2 . '/f/' . rawurlencode($linkId) . '.pkg';
            }
            // The app's own icon, already served as a plain file next to this script (manifest.php uses
            // the same one) - the console's download queue has never been seen to show one for a
            // self-update without this, since the request used to send none at all.
            $icon = ($https ? 'https' : 'http') . '://' . (string)($_SERVER['HTTP_HOST'] ?? 'localhost')
                . $dir2 . '/icons/icon-512.png';
            api_json(['ready' => true, 'size' => filesize($file), 'tag' => $tag, 'url' => $url, 'icon' => $icon]);
        }
        api_serve($file, "Geode-$tag.pkg", 'application/octet-stream');

    default:
        api_json(['error' => 'Route inconnue'], 404);
}
