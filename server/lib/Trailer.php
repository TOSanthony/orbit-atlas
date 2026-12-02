<?php
declare(strict_types=1);

/**
 * Bande-annonce YouTube lue par le NAS : yt-dlp la télécharge dans un fichier unique
 * (data/trailers/<id>.mp4, les autres sont effacés) et PHP l'envoie pendant qu'il grandit.
 * Optionnel : data/cookies.txt (export Netscape d'un navigateur connecté) si YouTube refuse l'adresse IP.
 */
final class Trailer
{
    private static function binary(): string
    {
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

    private static function running(string $pidFile): bool
    {
        $pid = (int)@file_get_contents($pidFile);
        return $pid > 1 && is_dir('/proc/' . $pid);
    }

    public static function stream(string $v): void
    {
        $dir = ATLAS_DATA . '/trailers';
        @mkdir($dir, 0775, true);
        $file = $dir . '/' . $v . '.mp4';
        $part = $file . '.part';
        $pidFile = $dir . '/' . $v . '.pid';
        if (!is_file($file) && !self::running($pidFile)) {
            $bin = self::binary();
            $off = in_array('shell_exec', array_map('trim', explode(',', (string)ini_get('disable_functions'))), true);
            if ($bin === '' || !function_exists('shell_exec') || $off) {
                http_response_code(503);
                header('Content-Type: text/plain; charset=utf-8');
                echo $off || !function_exists('shell_exec')
                    ? "PHP n'a pas le droit de lancer des commandes (disable_functions contient shell_exec).\n"
                    : "yt-dlp introuvable. Installe-le dans /usr/local/bin/yt-dlp (ou définis ATLAS_YTDLP).\n";
                return;
            }
            // Un seul fichier : celui des autres vidéos disparaît.
            foreach (glob($dir . '/*') ?: [] as $f) {
                if (!str_starts_with(basename($f), $v . '.') && is_file($f)) {
                    @unlink($f);
                }
            }
            @unlink($part);
            $cookies = ATLAS_DATA . '/cookies.txt';
            $cmd = 'nohup ' . escapeshellarg($bin)
                . ' --no-playlist --no-warnings -q --no-progress --no-cache-dir'
                . ' -f ' . escapeshellarg('18/best[ext=mp4][height<=720]/best[height<=720]/best')
                . (is_file($cookies) ? ' --cookies ' . escapeshellarg($cookies) : '')
                . ' -o ' . escapeshellarg($file)
                . ' ' . escapeshellarg('https://www.youtube.com/watch?v=' . $v)
                . ' > ' . escapeshellarg($dir . '/' . $v . '.log') . ' 2>&1 & echo $!';
            file_put_contents($pidFile, trim((string)shell_exec($cmd)));
        }
        @set_time_limit(0);
        ignore_user_abort(false);
        while (ob_get_level() > 0) {
            @ob_end_clean();
        }
        // Attendre que le fichier apparaisse (au plus 40 s).
        $src = '';
        for ($i = 0; $i < 200 && $src === ''; $i++) {
            if (is_file($file)) {
                $src = $file;
            } elseif (is_file($part) && filesize($part) > 0) {
                $src = $part;
            } elseif (!self::running($pidFile) && $i > 5) {
                break;
            } else {
                usleep(200000);
            }
        }
        if ($src === '' || !($fh = @fopen($src, 'rb'))) {
            http_response_code(502);
            return;
        }
        header('Content-Type: video/mp4');
        header('Cache-Control: no-store');
        header('Accept-Ranges: none');
        if ($src === $file) {
            header('Content-Length: ' . filesize($file));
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
            if (is_file($file) && !self::running($pidFile)) {
                break; // terminé : tout a été lu
            }
            if (!self::running($pidFile) && $idle > 5) {
                break; // yt-dlp s'est arrêté sans finir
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
