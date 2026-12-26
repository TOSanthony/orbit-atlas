<?php
declare(strict_types=1);

/**
 * Bande-annonce YouTube lue par le NAS : yt-dlp la télécharge dans un fichier unique
 * (data/trailers/<id>.mp4, les autres sont effacés) et PHP l'envoie pendant qu'il grandit.
 * Optionnel : data/cookies.txt (export Netscape d'un navigateur connecté) si YouTube refuse l'adresse IP.
 */
final class Trailer
{
    /** Dossier du binaire installé depuis l'administration : lib/bin, sinon data/bin si lib n'est pas inscriptible. */
    private static function binDir(bool $forWrite = false): string
    {
        $lib = __DIR__ . '/bin';
        if (!$forWrite) {
            return is_file($lib . '/yt-dlp') ? $lib : ATLAS_DATA . '/bin';
        }
        @mkdir($lib, 0775, true);
        if (is_dir($lib) && is_writable($lib)) {
            return $lib;
        }
        @mkdir(ATLAS_DATA . '/bin', 0775, true);
        return ATLAS_DATA . '/bin';
    }

    /** Dossier temporaire : créé une fois, réutilisé par env() et les cookies ci-dessous. */
    private static function tmpDir(): string
    {
        $t = ATLAS_DATA . '/tmp';
        @mkdir($t, 0775, true);
        return $t;
    }

    /** Préfixe de commande : yt-dlp se décompresse dans TMPDIR, et /tmp est souvent monté sans exécution (noexec) sur Synology. */
    private static function env(): string
    {
        $t = self::tmpDir();
        return 'TMPDIR=' . escapeshellarg($t) . ' HOME=' . escapeshellarg($t) . ' ';
    }

    public static function version(): string
    {
        $bin = self::binary();
        if ($bin === '' || !function_exists('shell_exec')) {
            return '';
        }
        return trim((string)@shell_exec(self::env() . escapeshellarg($bin) . ' --version 2>&1'));
    }

    public static function denoPath(): string
    {
        foreach ([__DIR__ . '/bin/deno', ATLAS_DATA . '/bin/deno'] as $p) {
            if (is_executable($p)) {
                return $p;
            }
        }
        return '';
    }

    /** yt-dlp a besoin d'un moteur JavaScript (deno) pour déchiffrer les adresses des vidéos YouTube. @return array{0:bool,1:string} */
    public static function installDeno(): array
    {
        $arch = php_uname('m');
        $asset = in_array($arch, ['aarch64', 'arm64'], true) ? 'deno-aarch64-unknown-linux-gnu.zip' : 'deno-x86_64-unknown-linux-gnu.zip';
        $dir = self::binDir(true);
        $zip = $dir . '/deno.zip';
        $fh = @fopen($zip, 'wb');
        if (!$fh) {
            return [false, 'Impossible d\'écrire dans ' . $dir . '.'];
        }
        $ch = curl_init('https://github.com/denoland/deno/releases/latest/download/' . $asset);
        curl_setopt_array($ch, [CURLOPT_FILE => $fh, CURLOPT_FOLLOWLOCATION => true, CURLOPT_MAXREDIRS => 5,
            CURLOPT_TIMEOUT => 300, CURLOPT_CONNECTTIMEOUT => 15, CURLOPT_USERAGENT => 'Geode/' . ATLAS_VERSION]);
        $ok = curl_exec($ch);
        $code = (int)curl_getinfo($ch, CURLINFO_RESPONSE_CODE);
        curl_close($ch);
        fclose($fh);
        if ($ok === false || $code !== 200 || filesize($zip) < 5000000) {
            @unlink($zip);
            return [false, 'Téléchargement de deno impossible (HTTP ' . $code . ').'];
        }
        $done = false;
        if (class_exists('ZipArchive')) {
            $z = new ZipArchive();
            if ($z->open($zip) === true) {
                $done = $z->extractTo($dir, ['deno']);
                $z->close();
            }
        }
        if (!$done && function_exists('shell_exec')) {
            @shell_exec('unzip -o ' . escapeshellarg($zip) . ' deno -d ' . escapeshellarg($dir) . ' 2>&1');
            $done = is_file($dir . '/deno');
        }
        @unlink($zip);
        if (!$done) {
            return [false, "deno téléchargé mais impossible à extraire (ni l'extension zip de PHP, ni la commande unzip)."];
        }
        @chmod($dir . '/deno', 0755);
        $v = trim((string)@shell_exec(self::env() . escapeshellarg($dir . '/deno') . ' --version 2>&1'));
        return preg_match('/^deno \d/', $v) ? [true, strtok($v, "\n")] : [false, 'deno ne se lance pas : ' . substr($v, 0, 200)];
    }

    private static function potBinary(): string
    {
        foreach ([__DIR__ . '/bin/bgutil-pot', ATLAS_DATA . '/bin/bgutil-pot'] as $p) {
            if (is_executable($p)) {
                return $p;
            }
        }
        return '';
    }

    public static function potVersion(): string
    {
        $bin = self::potBinary();
        if ($bin === '' || !function_exists('shell_exec')) {
            return '';
        }
        return trim((string)@shell_exec(self::env() . escapeshellarg($bin) . ' --version 2>&1'));
    }

    private static function potPluginDir(): string
    {
        return dirname(self::potBinary()) . '/yt-dlp-plugins';
    }

    /** Télécharge bgutil-pot (génère le jeton PO que YouTube exige de plus en plus, sans quoi il
     * traite yt-dlp comme un robot et bloque avec « Sign in to confirm you're not a bot ») et le
     * greffon Python que yt-dlp charge pour aller le chercher. @return array{0:bool,1:string} */
    public static function installPot(): array
    {
        if (!function_exists('curl_init')) {
            return [false, "L'extension PHP curl est nécessaire pour télécharger bgutil-pot."];
        }
        $arch = php_uname('m');
        $asset = in_array($arch, ['aarch64', 'arm64'], true) ? 'bgutil-pot-linux-aarch64' : 'bgutil-pot-linux-x86_64';
        $dir = self::binDir(true);
        $dest = $dir . '/bgutil-pot';
        $tmp = $dest . '.tmp';
        $fh = @fopen($tmp, 'wb');
        if (!$fh) {
            return [false, 'Impossible d\'écrire dans ' . $dir . ' (droits du dossier).'];
        }
        $ch = curl_init('https://github.com/jim60105/bgutil-ytdlp-pot-provider-rs/releases/latest/download/' . $asset);
        curl_setopt_array($ch, [CURLOPT_FILE => $fh, CURLOPT_FOLLOWLOCATION => true, CURLOPT_MAXREDIRS => 5,
            CURLOPT_TIMEOUT => 300, CURLOPT_CONNECTTIMEOUT => 15, CURLOPT_USERAGENT => 'Geode/' . ATLAS_VERSION]);
        $ok = curl_exec($ch);
        $code = (int)curl_getinfo($ch, CURLINFO_RESPONSE_CODE);
        $err = curl_error($ch);
        curl_close($ch);
        fclose($fh);
        if ($ok === false || $code !== 200 || filesize($tmp) < 1000000) {
            @unlink($tmp);
            return [false, 'Téléchargement impossible (HTTP ' . $code . ($err !== '' ? ', ' . $err : '') . ').'];
        }
        @chmod($tmp, 0755);
        if (!@rename($tmp, $dest)) {
            @unlink($tmp);
            return [false, 'Impossible de remplacer ' . $dest . '.'];
        }
        // Le greffon lui-même n'est que des fichiers Python (pas de binaire) : yt-dlp les charge
        // depuis le dossier qu'on lui passera ensuite via --plugin-dirs (ensurePot()).
        $pluginDir = self::potPluginDir() . '/bgutil-ytdlp-pot-provider';
        @mkdir($pluginDir, 0775, true);
        $zip = $dir . '/bgutil-pot-plugin.tmp.zip';
        $pluginMsg = '';
        $pfh = @fopen($zip, 'wb');
        if (!$pfh) {
            $pluginMsg = "greffon yt-dlp : impossible d'écrire dans $dir.";
        } else {
            $pch = curl_init('https://github.com/jim60105/bgutil-ytdlp-pot-provider-rs/releases/latest/download/bgutil-ytdlp-pot-provider-rs.zip');
            curl_setopt_array($pch, [CURLOPT_FILE => $pfh, CURLOPT_FOLLOWLOCATION => true, CURLOPT_MAXREDIRS => 5,
                CURLOPT_TIMEOUT => 60, CURLOPT_CONNECTTIMEOUT => 15, CURLOPT_USERAGENT => 'Geode/' . ATLAS_VERSION]);
            $pok = curl_exec($pch);
            $pcode = (int)curl_getinfo($pch, CURLINFO_RESPONSE_CODE);
            curl_close($pch);
            fclose($pfh);
            $pluginOk = false;
            if ($pok !== false && $pcode === 200 && filesize($zip) > 1000) {
                if (class_exists('ZipArchive')) {
                    $z = new ZipArchive();
                    if ($z->open($zip) === true) {
                        $pluginOk = $z->extractTo($pluginDir);
                        $z->close();
                    }
                }
                if (!$pluginOk && function_exists('shell_exec')) {
                    @shell_exec('unzip -o ' . escapeshellarg($zip) . ' -d ' . escapeshellarg($pluginDir) . ' 2>&1');
                    $pluginOk = is_file($pluginDir . '/yt_dlp_plugins/extractor/getpot_bgutil.py');
                }
                $pluginMsg = $pluginOk ? 'greffon yt-dlp installé.'
                    : "greffon téléchargé mais impossible à extraire (ni l'extension zip de PHP, ni la commande unzip).";
            } else {
                $pluginMsg = 'greffon yt-dlp : téléchargement impossible (HTTP ' . $pcode . ').';
            }
            @unlink($zip);
        }
        $v = self::potVersion();
        return [true, 'bgutil-pot ' . ($v !== '' ? substr($v, 0, 60) . ' ' : '') . 'installé dans ' . $dir . '. ' . $pluginMsg];
    }

    /** Un process écoute-t-il déjà sur ce port local (que ce soit lui ou un autre) ? Un simple test
     * de connexion TCP, pas d'appel à une adresse de son API dont on ne veut pas dépendre. */
    private static function potListening(int $port): bool
    {
        $fp = @fsockopen('127.0.0.1', $port, $errno, $errstr, 1.0);
        if ($fp === false) {
            return false;
        }
        fclose($fp);
        return true;
    }

    /** Démarre bgutil-pot si besoin, pour que yt-dlp obtienne un jeton PO valide. Best effort : s'il
     * n'est pas installé ou ne démarre pas, on renvoie '' et yt-dlp continue sans, comme avant. */
    private static function ensurePot(): string
    {
        $bin = self::potBinary();
        if ($bin === '') {
            return '';
        }
        $port = 4416;
        if (!self::potListening($port)) {
            $logFile = self::tmpDir() . '/bgutil-pot.log';
            $cmd = self::env() . 'nohup ' . escapeshellarg($bin) . ' server --port ' . $port
                . ' > ' . escapeshellarg($logFile) . ' 2>&1 & echo $!';
            @shell_exec($cmd);
            for ($i = 0; $i < 15 && !self::potListening($port); $i++) {
                usleep(200000);
            }
        }
        return self::potListening($port) ? self::potPluginDir() : '';
    }

    /** Télécharge (ou met à jour) yt-dlp depuis GitHub. @return array{0:bool,1:string} */
    public static function install(): array
    {
        if (!function_exists('curl_init')) {
            return [false, "L'extension PHP curl est nécessaire pour télécharger yt-dlp."];
        }
        $arch = php_uname('m');
        $asset = in_array($arch, ['aarch64', 'arm64'], true) ? 'yt-dlp_linux_aarch64' : 'yt-dlp_linux';
        $dir = self::binDir(true);
        $dest = $dir . '/yt-dlp';
        $tmp = $dest . '.tmp';
        $fh = @fopen($tmp, 'wb');
        if (!$fh) {
            return [false, 'Impossible d\'écrire dans ' . $dir . ' (droits du dossier).'];
        }
        $ch = curl_init('https://github.com/yt-dlp/yt-dlp/releases/latest/download/' . $asset);
        curl_setopt_array($ch, [CURLOPT_FILE => $fh, CURLOPT_FOLLOWLOCATION => true, CURLOPT_MAXREDIRS => 5,
            CURLOPT_TIMEOUT => 300, CURLOPT_CONNECTTIMEOUT => 15, CURLOPT_USERAGENT => 'Geode/' . ATLAS_VERSION]);
        $ok = curl_exec($ch);
        $code = (int)curl_getinfo($ch, CURLINFO_RESPONSE_CODE);
        $err = curl_error($ch);
        curl_close($ch);
        fclose($fh);
        if ($ok === false || $code !== 200 || filesize($tmp) < 5000000) {
            @unlink($tmp);
            return [false, 'Téléchargement impossible (HTTP ' . $code . ($err !== '' ? ', ' . $err : '') . ').'];
        }
        @chmod($tmp, 0755);
        if (!@rename($tmp, $dest)) {
            @unlink($tmp);
            return [false, 'Impossible de remplacer ' . $dest . '.'];
        }
        $v = self::version();
        if ($v === '' || !preg_match('/^\d{4}\.\d{2}\.\d{2}/', $v)) {
            return [false, 'Installé, mais il ne se lance pas : ' . ($v !== '' ? substr($v, 0, 200) : 'aucune réponse (PHP ne peut pas exécuter de commandes ?)')];
        }
        [$dOk, $dTxt] = self::installDeno();
        return [true, 'yt-dlp ' . $v . ' installé dans ' . $dir . '. ' . ($dOk ? $dTxt . ' installé aussi.' : 'Moteur JavaScript : ' . $dTxt)];
    }

    private static function binary(): string
    {
        foreach ([__DIR__ . '/bin/yt-dlp', ATLAS_DATA . '/bin/yt-dlp'] as $p) {
            if (is_executable($p)) {
                return $p;
            }
        }
        if (defined('ATLAS_YTDLP') && is_executable((string)ATLAS_YTDLP)) {
            return (string)ATLAS_YTDLP;
        }
        foreach (['/usr/local/bin/yt-dlp', '/usr/local/bin/yt-dlp_linux', '/usr/bin/yt-dlp', '/opt/bin/yt-dlp', '/volume1/@appstore/python3/bin/yt-dlp'] as $p) {
            if (is_executable($p)) {
                return $p;
            }
        }
        $w = trim((string)@shell_exec('command -v yt-dlp 2>/dev/null'));
        return $w !== '' && is_executable($w) ? $w : '';
    }

    /** yt-dlp tourne-t-il encore ? /proc peut être inaccessible à PHP (open_basedir) : on regarde aussi si le fichier grandit. */
    private static function running(string $pidFile, string $part = ''): bool
    {
        $pid = (int)@file_get_contents($pidFile);
        if ($pid > 1) {
            if (function_exists('posix_kill') && @posix_kill($pid, 0)) {
                return true;
            }
            if (@is_dir('/proc/' . $pid)) {
                return true;
            }
        }
        clearstatcache();
        $t = $part !== '' && is_file($part) ? (int)@filemtime($part) : 0;
        if ($t === 0 && is_file($pidFile)) {
            $t = (int)@filemtime($pidFile); // vient de démarrer
        }
        return $t > 0 && time() - $t < 25;
    }

    /** $p : 'v' = l'image seule, 'a' = le son seul (YouTube ne donne plus de fichier unique image + son). */
    /** yt-dlp doesn't just read --cookies, it writes the refreshed jar back to the same path
     * on exit — and the account PHP runs as often can't (data/cookies.txt is edited by hand
     * or by another process, so it's not necessarily PHP's own file to write): that crashes
     * yt-dlp with a PermissionError after the real work is already done, right as it's closing
     * up. Point it at a throwaway copy in the (writable) tmp dir instead, so it has somewhere
     * of its own to write. Returns the ' --cookies ...' argument, or '' if there is none. */
    private static function cookiesArg(): string
    {
        $cookies = ATLAS_DATA . '/cookies.txt';
        if (!is_file($cookies)) {
            return '';
        }
        $cookiesCopy = self::tmpDir() . '/cookies.txt';
        return @copy($cookies, $cookiesCopy) ? ' --cookies ' . escapeshellarg($cookiesCopy) : '';
    }

    /** The video/audio format selectors trailers are fetched with — shared by stream() (download)
     * and resolveUrls() (resolve-only) so both pick the exact same renditions. */
    private static function formats(): array
    {
        return [
            // 1080p30-ish AVC first (the console's software decoder sustains it); 60fps AVC
            // at any height falls back behind 720p AVC, which stays smooth at any frame rate
            // - a 1080p60 stream is otherwise picked and the decoder can't keep up (confirmed
            // on real hardware: continuous, escalating dropped frames, not an occasional one).
            'v' => 'bestvideo[height<=1080][fps<=31][vcodec^=avc1]/bestvideo[height<=720][vcodec^=avc1]/'
                 . 'bestvideo[height<=1080][vcodec^=avc1]/bestvideo[height<=720][vcodec!^=av01]/'
                 . 'bestvideo[height<=1080][vcodec!^=av01]/bestvideo[height<=720]/bestvideo',
            'a' => 'bestaudio[ext=m4a]/bestaudio',
        ];
    }

    /** Resolves the direct googlevideo.com URLs for a trailer's video and audio, through the same
     * yt-dlp + bgutil-pot (PO token) + cookies pipeline stream() uses to get past YouTube's bot
     * check — but with -g (resolve only, no download), so it answers in a couple of seconds and
     * the app can open Google's CDN directly instead of going through the growing-file relay
     * below (which is what the 416/partial-file bugs come from). The NAS and the console share
     * the same WAN IP, so a URL resolved here is valid for the console too.
     * @return array{0:bool,1:string,2:string} ok, video url, audio url (or an error message in video) */
    public static function resolveUrls(string $v): array
    {
        $bin = self::binary();
        if ($bin === '' || !function_exists('shell_exec')) {
            return [false, 'yt-dlp introuvable.', ''];
        }
        $formats = self::formats();
        $pluginDir = self::ensurePot();
        $cmd = self::env() . escapeshellarg($bin)
            . ' --no-playlist --no-cache-dir --no-warnings'
            . (self::denoPath() !== '' ? ' --js-runtimes ' . escapeshellarg('deno:' . self::denoPath()) . ' --remote-components ejs:github' : '')
            . ($pluginDir !== '' ? ' --plugin-dirs ' . escapeshellarg($pluginDir) : '')
            . ' -f ' . escapeshellarg($formats['v'] . ',' . $formats['a'])
            . self::cookiesArg()
            . ' -g ' . escapeshellarg('https://www.youtube.com/watch?v=' . $v)
            . ' 2>&1';
        $out = trim((string)@shell_exec($cmd));
        $lines = array_values(array_filter(array_map('trim', explode("\n", $out)), fn($l) => str_starts_with($l, 'http')));
        if (count($lines) < 2) {
            return [false, $out !== '' ? substr($out, -500) : 'yt-dlp: no URL', ''];
        }
        // yt-dlp prints one URL per requested format, in the order given to -f: video then audio.
        return [true, $lines[0], $lines[1]];
    }

    public static function stream(string $v, string $p): void
    {
        $p = $p === 'a' ? 'a' : 'v';
        $dir = ATLAS_DATA . '/trailers';
        @mkdir($dir, 0775, true);
        $file = $dir . '/' . $v . '.' . $p . ($p === 'a' ? '.m4a' : '.mp4');
        $part = $file . '.part';
        $pidFile = $dir . '/' . $v . '.' . $p . '.pid';
        $logFile = $dir . '/' . $v . '.' . $p . '.log';
        if (!is_file($file) && !self::running($pidFile, $part)) {
            $bin = self::binary();
            $off = in_array('shell_exec', array_map('trim', explode(',', (string)ini_get('disable_functions'))), true);
            if ($bin === '' || !function_exists('shell_exec') || $off) {
                http_response_code(503);
                header('Content-Type: text/plain; charset=utf-8');
                echo $off || !function_exists('shell_exec')
                    ? "PHP n'a pas le droit de lancer des commandes (disable_functions contient shell_exec).\n"
                    : "yt-dlp introuvable. Installe-le depuis l'administration.\n";
                return;
            }
            // Un seul fichier par flux : ceux des autres vidéos disparaissent.
            foreach (glob($dir . '/*') ?: [] as $f) {
                if (!str_starts_with(basename($f), $v . '.') && is_file($f)) {
                    @unlink($f);
                }
            }
            @unlink($part);
            $format = self::formats()[$p];
            $cookiesArg = self::cookiesArg();
            // Le jeton PO (bgutil-pot) fait passer yt-dlp pour un vrai client authentifié auprès de
            // YouTube ; sans lui, les cookies seuls suffisent de moins en moins. Si bgutil-pot n'est
            // pas installé ou ne démarre pas, pluginDir est '' et yt-dlp tourne comme avant.
            $pluginDir = self::ensurePot();
            $cmd = self::env() . 'nohup ' . escapeshellarg($bin)
                . ' --no-playlist --no-progress --no-cache-dir'
                . (self::denoPath() !== '' ? ' --js-runtimes ' . escapeshellarg('deno:' . self::denoPath()) . ' --remote-components ejs:github' : '')
                . ($pluginDir !== '' ? ' --plugin-dirs ' . escapeshellarg($pluginDir) : '')
                . ' -f ' . escapeshellarg($format)
                . $cookiesArg
                . ' -o ' . escapeshellarg($file)
                . ' ' . escapeshellarg('https://www.youtube.com/watch?v=' . $v)
                . ' > ' . escapeshellarg($logFile) . ' 2>&1 & echo $!';
            file_put_contents($pidFile, trim((string)shell_exec($cmd)));
        }
        @set_time_limit(0);
        ignore_user_abort(false);
        while (ob_get_level() > 0) {
            @ob_end_clean();
        }
        // Attendre que le fichier apparaisse (au plus 60 s). Tant qu'il est encore en train
        // de grandir (.part), on attend en plus qu'il y ait une vraie avance de constituée
        // (quelques secondes de vidéo/audio) avant de commencer à l'envoyer : sinon la
        // lecture démarre pile au ras du téléchargement, et le moindre ralentissement de
        // yt-dlp (donc de YouTube) se voit aussitôt à l'écran comme un à-coup. Si yt-dlp a
        // fini avant d'atteindre ce seuil (bande-annonce courte), on n'attend pas plus : il
        // n'y a plus rien à rattraper.
        $prebuffer = $p === 'a' ? 400000 : 2000000;
        $src = '';
        for ($i = 0; $i < 300 && $src === ''; $i++) {
            $done = !self::running($pidFile, $part);
            // Pour l'audio, yt-dlp renomme .part en .m4a dès le téléchargement terminé, PUIS lance
            // FixupM4a (remux +faststart vers un fichier temporaire, puis bascule dessus) : si on
            // ouvre $file et qu'on lit sa taille pendant cette fenêtre, fopen() peut voir l'ancien
            // fichier et filesize() le nouveau (ou l'inverse) — un Content-Length qui ne correspond
            // plus à ce que la connexion envoie réellement, et que le lecteur PS5 prend pour un
            // flux corrompu ("Invalid data found when processing input"). On n'utilise $file comme
            // source stable qu'une fois yt-dlp (et donc FixupM4a) entièrement terminé.
            if (is_file($file) && $done) {
                $src = $file;
            } elseif (is_file($part) && filesize($part) > 0
                      && (filesize($part) >= $prebuffer || $done)) {
                $src = $part;
            } elseif ($done && $i > 5) {
                break;
            } else {
                usleep(200000);
            }
        }
        if ($src === '' || !($fh = @fopen($src, 'rb'))) {
            http_response_code(502);
            header('Content-Type: text/plain; charset=utf-8');
            $log = @file_get_contents($logFile);
            echo "yt-dlp n'a rien produit.\n" . (self::running($pidFile, $part) ? "(il tourne encore : réessaie dans quelques secondes)\n" : '')
                . ($log !== false && trim($log) !== '' ? "\n" . substr(trim($log), -1800) . "\n" : "(aucun message de yt-dlp)\n");
            return;
        }
        header('Content-Type: ' . ($p === 'a' ? 'audio/mp4' : 'video/mp4'));
        header('Cache-Control: no-store');
        header('Accept-Ranges: bytes');
        // La console se reconnecte avec « Range: bytes=N- » si la lecture est coupée : on reprend là, sans renvoyer le début.
        $start = 0;
        if (preg_match('/^bytes=(\d+)-/', (string)($_SERVER['HTTP_RANGE'] ?? ''), $rm)) {
            $start = (int)$rm[1];
        }
        if ($src === $file) {
            $size = filesize($file);
            if ($start >= $size) {
                http_response_code(416);
                header('Content-Range: bytes */' . $size);
                fclose($fh);
                return;
            }
            if ($start > 0) {
                http_response_code(206);
                header('Content-Range: bytes ' . $start . '-' . ($size - 1) . '/' . $size);
            }
            header('Content-Length: ' . ($size - $start));
        } elseif ($start > 0) {
            // Le fichier grossit encore : pas de taille totale à donner. Mais « bytes X-*/* »
            // n'est pas un Content-Range valide (RFC 7233 veut un dernier octet réel, jamais
            // une étoile) ; un client qui s'appuie dessus pour recaler sa position de lecture
            // peut se retrouver décalé par rapport à ce qui suit. On ne promet jamais non plus
            // des octets au-delà de ce qui est réellement écrit : ça resterait bloqué en
            // attendant du contenu qui n'existe pas encore, pour une position qu'on ne peut de
            // toute façon pas garantir correcte une fois écrite.
            clearstatcache();
            $known = @filesize($src);
            // Le téléchargement grossit en continu : un Range juste en avance de quelques
            // centaines de ms sur ce qui est déjà écrit n'est pas "hors limites", juste pas
            // encore là. Un 416 immédiat ici a été vu provoquer un flux désynchronisé côté
            // ffmpeg (erreurs de décodage juste après la reprise) ; on attend donc un peu que
            // yt-dlp rattrape avant de conclure que ça ne viendra pas.
            for ($j = 0; $j < 50 && ($known === false || $start >= $known) && self::running($pidFile, $part); $j++) {
                usleep(100000);
                clearstatcache();
                $known = @filesize($src);
            }
            if ($known === false || $start >= $known) {
                http_response_code(416);
                header('Content-Range: bytes */' . ($known !== false ? $known : 0));
                fclose($fh);
                return;
            }
            http_response_code(206);
            header('Content-Range: bytes ' . $start . '-' . ($known - 1) . '/*');
        }
        if ($start > 0) {
            fseek($fh, $start);
        }
        $idle = 0;
        while (!connection_aborted()) {
            $d = fread($fh, 262144);
            if ($d !== false && $d !== '') {
                echo $d;
                flush();
                $idle = 0;
                continue;
            }
            clearstatcache();
            if (is_file($file)) {
                // $fh peut être resté ouvert sur .part (renommé entre-temps en $file, sous le
                // même inode) : le dernier fread() ci-dessus a pu tomber pile entre la dernière
                // écriture de yt-dlp et ce renommage, sans avoir encore lu ces derniers octets.
                // Une relecture avant de conclure que tout est envoyé, sinon la fin du fichier
                // (souvent des métadonnées qu'il faut pour le décodage) part à la trappe et le
                // lecteur PS5 voit un flux tronqué, donc corrompu.
                fseek($fh, 0, SEEK_CUR);
                $d = fread($fh, 262144);
                if ($d !== false && $d !== '') {
                    echo $d;
                    flush();
                    $idle = 0;
                    continue;
                }
                break;
            }
            if (!self::running($pidFile, $part) && $idle > 5) {
                break;
            }
            if (++$idle > 600) {
                break;
            }
            usleep(100000);
            fseek($fh, 0, SEEK_CUR);
        }
        fclose($fh);
    }
}
