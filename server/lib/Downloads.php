<?php
declare(strict_types=1);

/**
 * Compteur de téléchargements par fichier (le même id que index.json/`r=file`) : combien de fois
 * l'app a confirmé avoir remis ce PKG à l'installateur de la console. Un seul fichier JSON
 * (data/downloads.json), protégé par un verrou le temps de l'incrément pour rester correct si
 * deux consoles téléchargent en même temps.
 */
final class Downloads
{
    private static function file(): string
    {
        return ATLAS_DATA . '/downloads.json';
    }

    public static function increment(string $id): void
    {
        if ($id === '') {
            return;
        }
        $f = self::file();
        @mkdir(dirname($f), 0775, true);
        $fh = @fopen($f, 'c+');
        if ($fh === false) {
            return;
        }
        if (flock($fh, LOCK_EX)) {
            $raw = stream_get_contents($fh);
            $data = ($raw !== false && $raw !== '') ? json_decode($raw, true) : [];
            if (!is_array($data)) {
                $data = [];
            }
            $data[$id] = ((int)($data[$id] ?? 0)) + 1;
            ftruncate($fh, 0);
            rewind($fh);
            fwrite($fh, json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
            fflush($fh);
            flock($fh, LOCK_UN);
        }
        fclose($fh);
    }

    public static function count(string $id): int
    {
        $data = atlas_json_read(self::file(), []);
        return is_array($data) ? (int)($data[$id] ?? 0) : 0;
    }

    /** id => count, pour la page d'admin. */
    public static function all(): array
    {
        $data = atlas_json_read(self::file(), []);
        return is_array($data) ? $data : [];
    }
}
