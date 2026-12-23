<?php
declare(strict_types=1);

/** Parcourt le dossier de jeux, lit les PKG, interroge IGDB/RAWG, écrit data/catalog.json. */
final class Scanner
{
    private array $status = [];
    private const STATUS_FILE = '/scan_status.json';
    private const KEEP_LOGS = 15;
    private string $logPath = '';
    private int $started = 0;

    public function __construct(private array $cfg)
    {
    }

    /** @return array<string,string> chemin relatif => chemin absolu */
    public static function listPkgs(string $dir): array
    {
        $out = [];
        if ($dir === '' || !is_dir($dir)) {
            return $out;
        }
        $it = new RecursiveIteratorIterator(
            new RecursiveDirectoryIterator($dir, FilesystemIterator::SKIP_DOTS | FilesystemIterator::FOLLOW_SYMLINKS),
            RecursiveIteratorIterator::LEAVES_ONLY,
            RecursiveIteratorIterator::CATCH_GET_CHILD
        );
        $base = rtrim($dir, '/\\');
        foreach ($it as $f) {
            if ($f->isFile() && strtolower($f->getExtension()) === 'pkg') {
                $abs = $f->getPathname();
                $out[ltrim(substr($abs, strlen($base)), '/\\')] = $abs;
            }
        }
        ksort($out, SORT_NATURAL | SORT_FLAG_CASE);
        return $out;
    }

    /** Journaux complets des scans, du plus récent au plus ancien. @return string[] noms de fichiers */
    public static function logFiles(): array
    {
        $f = glob(ATLAS_DATA . '/logs/scan-2*.log') ?: [];
        rsort($f);
        return array_map('basename', $f);
    }

    private function openLog(): void
    {
        $dir = ATLAS_DATA . '/logs';
        @mkdir($dir, 0775, true);
        $this->logPath = $dir . '/scan-' . date('Ymd-His') . '.log';
        $this->status['logfile'] = basename($this->logPath);
        foreach (array_slice(self::logFiles(), self::KEEP_LOGS - 1) as $old) {
            @unlink($dir . '/' . $old);
        }
    }

    public static function status(): array
    {
        $s = atlas_json_read(ATLAS_DATA . self::STATUS_FILE, ['state' => 'idle']);
        if (($s['state'] ?? '') === 'running' && !self::lockIsHeld()) {
            $s['state'] = 'interrupted';
        }
        return $s;
    }

    public static function lockIsHeld(): bool
    {
        $fh = @fopen(ATLAS_DATA . '/scan.lock', 'c');
        if (!$fh) {
            return false;
        }
        $got = flock($fh, LOCK_EX | LOCK_NB);
        if ($got) {
            flock($fh, LOCK_UN);
        }
        fclose($fh);
        return !$got;
    }

    public function run(bool $full = false): void
    {
        atlas_ensure_dirs();
        $lock = fopen(ATLAS_DATA . '/scan.lock', 'c');
        if (!$lock || !flock($lock, LOCK_EX | LOCK_NB)) {
            throw new RuntimeException('Un scan est déjà en cours.');
        }
        $this->status = ['state' => 'running', 'started' => time(), 'total' => 0, 'done' => 0,
            'current' => '', 'found' => 0, 'errors' => 0, 'log' => [], 'phase' => 'Lecture des PKG'];
        $this->started = time();
        $this->openLog();
        $this->log('=== Scan ' . ($full ? 'complet' : 'normal') . ' · Géode ' . ATLAS_VERSION . ' · PHP ' . PHP_VERSION . ' ===');
        $this->log('Dossier : ' . $this->cfg['games_dir'] . ' · source des infos : ' . ($this->cfg['provider'] ?: 'aucune'));
        $this->flush();
        try {
            $this->doRun($full);
            $this->status['state'] = 'done';
            $this->status['phase'] = 'Terminé';
        } catch (Throwable $e) {
            $this->status['state'] = 'error';
            $this->log('ERREUR : ' . $e->getMessage() . ' (' . basename($e->getFile()) . ':' . $e->getLine() . ')');
            $this->status['errors']++;
        } finally {
            $this->log('=== Fin : ' . $this->status['state'] . ' en ' . (time() - $this->started) . ' s · ' . $this->status['errors'] . ' erreur(s) ===');
            $this->status['finished'] = time();
            $this->flush();
            flock($lock, LOCK_UN);
            fclose($lock);
        }
    }

    private function doRun(bool $full): void
    {
        $dir = rtrim((string)$this->cfg['games_dir'], '/\\');
        if ($dir === '' || !is_dir($dir)) {
            throw new RuntimeException('Dossier de jeux introuvable ou illisible : « ' . $dir . ' ». Vérifie le chemin et open_basedir.');
        }
        $pkgs = self::listPkgs($dir);
        $this->status['total'] = count($pkgs);
        $this->log(count($pkgs) . ' fichier(s) .pkg trouvé(s).');

        $cacheFile = ATLAS_DATA . '/cache/files.json';
        $cache = $full ? [] : (atlas_json_read($cacheFile, []) ?: []);
        $newCache = [];
        $index = [];
        $entries = [];

        foreach ($pkgs as $rel => $abs) {
            $this->status['current'] = $rel;
            $size = (int)@filesize($abs);
            $mtime = (int)@filemtime($abs);
            $c = $cache[$rel] ?? null;
            // Date d'ajout : la première fois que ce chemin apparaît dans le cache, jamais
            // la date de modification du fichier (elle suit la copie/l'upload, pas l'ajout
            // à la bibliothèque). Conservée telle quelle tant que le fichier reste en cache.
            $added = $c['first_seen'] ?? time();
            $fresh = !($c && ($c['v'] ?? 0) === 3 && $c['size'] === $size && $c['mtime'] === $mtime);
            $r = null;
            if (!$fresh) {
                $info = $c['info'];
            } else {
                try {
                    $r = PkgReader::read($abs);
                } catch (Throwable $e) {
                    // Un PKG illisible ne doit pas arrêter le scan : on le note et on continue avec son nom de fichier.
                    $this->status['errors']++;
                    $this->log('ERREUR de lecture : ' . $rel . ' : ' . $e->getMessage() . ' (' . basename($e->getFile()) . ':' . $e->getLine() . ')');
                    $r = ['info' => PkgReader::fillFromFilename([], basename($abs)), 'img' => [], 'format' => 'error', 'source' => 'filename', 'magic' => ''];
                }
                $info = $r['info'];
                $info['format'] = $r['format'];
                $info['source'] = $r['source'];
                $info['magic'] = $r['magic'] ?? '';
            }
            // L'emplacement fait foi : games / updates / dlc / apps, PS4 / PS5.
            $hint = PkgReader::folderHint($rel);
            $why = $hint['kind'] ? 'dossier' : (in_array($info['source'] ?? '', ['pkg', 'sidecar'], true) ? 'PKG' : 'nom du fichier');
            $info['kind'] = $hint['kind'] ?? $info['kind'];
            $info['platform'] = $hint['platform'] ?? (atlas_platform((string)$info['title_id']) ?: '');
            // Un dossier « PPSA01234 - Titre » rattache le PKG à son jeu quand le PKG ne se lit pas.
            $fi = PkgReader::folderInfo($rel);
            if ($fi) {
                $info['game_title'] = $fi['title']; // nomme le groupe quand le jeu lui-même n'est pas dans la bibliothèque
            }
            if ($fi && ($info['source'] ?? '') !== 'pkg') {
                $tid0 = (string)($info['title_id'] ?? '');
                if ($tid0 === '' || $tid0[0] === 'X') {
                    $info['title_id'] = $fi['title_id'];
                }
                if (in_array($info['kind'], ['game', 'app'], true)) {
                    $info['title'] = $fi['title'];
                }
            }
            if ($fresh) {
                foreach ($r['notes'] ?? [] as $note) {
                    $this->log('  ' . $rel . ' | ' . $note);
                }
                $have = array_keys(array_filter($r['img']));
                if (in_array('icon', $have, true) && !in_array('pic0', $have, true) && !in_array('pic1', $have, true)) {
                    $this->log('  ' . $rel . ' | seulement icon0 : ni pic0 ni pic1 dans ce fichier (' . $info['title_id'] . ')');
                }
                $this->saveImages($info['title_id'], $info['kind'], $r['img']);
            }
            $imgs = $r ? implode(',', array_keys(array_filter($r['img']))) : 'en cache';
            $this->log(sprintf('%s %s | %s | magic=%s | format=%s | source=%s | id=%s | type=%s (%s) | %s | v%s | « %s » | images : %s',
                $fresh ? 'LU   ' : 'CACHE', $rel, atlas_format_size($size), $info['magic'] ?? '?', $info['format'] ?? '?',
                $info['source'] ?? '?', $info['title_id'], $info['kind'], $why, $info['platform'] ?: 'plateforme ?',
                $info['version'] ?: '?', $info['title'], $imgs === '' ? 'aucune' : $imgs));
            $newCache[$rel] = ['v' => 3, 'size' => $size, 'mtime' => $mtime, 'first_seen' => $added, 'info' => $info];
            $id = substr(sha1($rel), 0, 16);
            $index[$id] = $rel;
            $entries[] = ['id' => $id, 'rel' => $rel, 'size' => $size, 'added' => $added, 'info' => $info];
            $this->status['done']++;
            $this->flush();
            // Au fur et à mesure : le travail déjà fait est gardé si le scan s'arrête, et le suivant repart d'ici.
            if ($this->status['done'] % 50 === 0) {
                atlas_json_write($cacheFile, $newCache + $cache);
            }
        }
        atlas_json_write($cacheFile, $newCache);
        atlas_json_write(ATLAS_DATA . '/index.json', $index);

        // Regroupement par TITLE_ID
        $games = [];
        foreach ($entries as $e) {
            $tid = atlas_safe_id($e['info']['title_id']);
            $g = &$games[$tid];
            $g ??= ['title_id' => $tid, 'title' => '', 'files' => []];
            if ($e['info']['kind'] === 'game' || $e['info']['kind'] === 'app') {
                $g['title'] = $e['info']['title'];
            } elseif (!empty($e['info']['game_title'])) {
                $g['folder_title'] = true;
                if (empty($g['from_folder'])) {
                    $g['title'] = $e['info']['game_title'];
                }
            } elseif ($g['title'] === '') {
                $g['title'] = $e['info']['title'];
            }
            if ($e['info']['kind'] === 'game' || $e['info']['kind'] === 'app') {
                $g['from_folder'] = true; // le titre du jeu lui-même ne sera plus remplacé
            }
            $g['files'][] = [
                'id' => $e['id'],
                'kind' => $e['info']['kind'],
                'platform' => $e['info']['platform'] ?? '',
                'title' => $e['info']['title'],
                'name' => basename($e['rel']),
                'version' => $e['info']['version'],
                'firmware' => $e['info']['firmware'],
                'content_id' => $e['info']['content_id'],
                'size' => $e['size'],
                'added_at' => gmdate('c', $e['added']),
                'download' => 'api.php?r=file&id=' . $e['id'],
            ];
            unset($g);
        }

        // Métadonnées en ligne (captures, vidéos, texte)
        $provider = $this->provider();
        $this->status['phase'] = $provider ? 'Recherche des infos en ligne' : 'Assemblage du catalogue';
        $this->status['total'] = count($games);
        $this->status['done'] = 0;
        $out = [];
        $sources = [];
        $order = ['game' => 0, 'patch' => 1, 'dlc' => 2, 'app' => 3];
        foreach ($games as $tid => $g) {
            $this->status['current'] = $g['title'];
            $hasBase = (bool)array_filter($g['files'], fn($f) => in_array($f['kind'], ['game', 'app'], true));
            $meta = ($provider && ($hasBase || !empty($g['folder_title']))) ? $this->metaFor($provider, $tid, $g['title'], $full) : null;
            if ($meta) {
                $this->fallbackArt($tid, $meta);
                $this->maybeCacheAgeRatingLogo($tid, $meta);
            }
            if ($meta) {
                $sources[$meta['source']] = true;
                $meta['screenshots'] = $this->maybeCacheShots($tid, $meta['screenshots'] ?? []);
            }
            usort($g['files'], fn($a, $b) => [$order[$a['kind']] ?? 9, $b['version']] <=> [$order[$b['kind']] ?? 9, $a['version']]);
            $out[] = [
                'id' => $tid,
                'title_id' => $tid,
                'title' => $g['title'],
                'platform' => (string)(array_values(array_filter(array_column($g['files'], 'platform')))[0] ?? atlas_platform($tid)),
                'icon' => is_file(atlas_media($tid, 'cover.png')) ? 'api.php?r=img&id=' . $tid . '&k=icon' : null,
                'background' => atlas_bg_file($tid) !== '' ? 'api.php?r=img&id=' . $tid . '&k=bg' : null,
                'description' => $meta['summary'] ?? '',
                'release_date' => $meta['release_date'] ?? '',
                'genres' => $meta['genres'] ?? [],
                'modes' => $meta['modes'] ?? [],
                'developers' => $meta['developers'] ?? [],
                'publishers' => $meta['publishers'] ?? [],
                'rating' => $meta['rating'] ?? null,
                'age_rating' => $meta['age_rating'] ?? null,
                'age_rating_logo' => is_file(atlas_media($tid, 'agerating.png')) ? 'api.php?r=img&id=' . $tid . '&k=agerating' : null,
                'age_rating_descriptors' => $meta['age_rating_descriptors'] ?? [],
                'collections' => $meta ? atlas_collections_of($meta) : [],
                'screenshots' => $meta['screenshots'] ?? [],
                'videos' => $meta['videos'] ?? [],
                'metadata_source' => $meta['source'] ?? null,
                'files' => $g['files'],
                'total_size' => array_sum(array_column($g['files'], 'size')),
            ];
            $this->status['done']++;
            $this->status['found'] = count($out);
            $this->flush();
        }
        // Petit fichier de chiffres pour l'administration : elle n'a plus à parcourir tout le dossier à chaque ouverture.
        atlas_json_write(ATLAS_DATA . '/stats.json', ['pkgs' => count($pkgs), 'games' => count($out), 'at' => time()]);
        usort($out, fn($a, $b) => strcasecmp($a['title'], $b['title']));

        atlas_json_write(ATLAS_DATA . '/catalog.json', [
            'schema' => 1,
            'generated_at' => gmdate('c'),
            'server' => ['name' => $this->cfg['site_name'], 'version' => ATLAS_VERSION],
            'sources' => array_keys($sources),
            'games' => $out,
        ]);
        $by = [];
        foreach ($entries as $e) {
            $k = ($e['info']['platform'] ?: '?') . ' ' . $e['info']['kind'];
            $by[$k] = ($by[$k] ?? 0) + 1;
        }
        ksort($by);
        $this->log('Répartition : ' . implode(' · ', array_map(fn($k, $n) => $k . ' ×' . $n, array_keys($by), $by)));
        $unreadable = array_filter($entries, fn($e) => str_starts_with((string)($e['info']['format'] ?? ''), 'unreadable'));
        $this->log(count($unreadable) . ' PKG au format non lu (infos tirées du nom ou de l\'en-tête) ; ' . count(array_filter($out, fn($g) => !$g['metadata_source'])) . ' jeu(x) sans infos en ligne.');
        $this->log('Catalogue écrit : ' . count($out) . ' jeu(x), ' . count($entries) . ' fichier(s).');
    }

    private function provider(): Igdb|Rawg|null
    {
        $p = $this->cfg['provider'];
        if ($p === 'igdb') {
            $i = new Igdb((string)$this->cfg['igdb_client_id'], (string)$this->cfg['igdb_client_secret']);
            return $i->available() ? $i : null;
        }
        if ($p === 'rawg') {
            $r = new Rawg((string)$this->cfg['rawg_key']);
            return $r->available() ? $r : null;
        }
        return null;
    }

    private function metaFor(Igdb|Rawg $provider, string $tid, string $title, bool $full): ?array
    {
        $f = ATLAS_DATA . '/cache/meta/' . $tid . '.json';
        $c = atlas_json_read($f);
        if (!$full && is_array($c)) {
            if (empty($c['miss'])) {
                return $c;
            }
            if (($c['at'] ?? 0) > time() - 86400) {
                return null; // déjà raté il y a moins de 24 h
            }
        }
        try {
            $m = $provider->lookup($title);
        } catch (Throwable $e) {
            $this->status['errors']++;
            $this->log($e->getMessage());
            return null; // erreur d'API ou de réseau : on ne met rien en cache
        }
        if (!$m) {
            $this->log('Aucune correspondance en ligne : ' . $title);
            atlas_json_write($f, ['miss' => true, 'at' => time()]);
            return null;
        }
        if (isset($m['summary'])) {
            $m['summary'] = self::stripLanguageFooter((string)$m['summary']);
        }
        atlas_json_write($f, $m);
        $this->log('Infos trouvées : ' . $title . ' → ' . ($m['name'] ?? '?'));
        return $m;
    }

    // Certains résumés scrapés (RAWG notamment) copient telle quelle la mention
    // boutique "Langues (support complet)" / "Langues (interface et sous-titres)"
    // à la suite du vrai texte : ce n'est pas un résumé, on la retire si elle
    // apparaît (tout ce qui suit le premier "LANGUES (" est coupé).
    private static function stripLanguageFooter(string $text): string
    {
        return rtrim(preg_replace('/\s*LANGUES\s*\([^)]*\).*$/isu', '', $text) ?? $text);
    }

    private function maybeCacheShots(string $tid, array $urls): array
    {
        if (!$this->cfg['cache_screenshots'] || !$urls) {
            return $urls;
        }
        $out = [];
        foreach (array_slice($urls, 0, 8) as $i => $u) {
            $n = $i + 1;
            $file = atlas_media($tid, 'shot' . $n . '.jpg');
            if (is_file($file) || Http::download($u, $file)) {
                $out[] = 'api.php?r=img&id=' . $tid . '&k=shot' . $n;
            } else {
                $out[] = $u;
            }
        }
        return $out;
    }

    /**
     * Le badge d'âge (PEGI/ESRB/…) : une poignée d'icônes IGDB fixes, réutilisées par de
     * nombreux jeux, mises en cache par jeu comme la pochette (plus simple que de les
     * partager entre jeux, et ça ne pèse que quelques Ko).
     */
    private function maybeCacheAgeRatingLogo(string $tid, array $meta): void
    {
        $file = atlas_media($tid, 'agerating.png');
        if (is_file($file) || empty($meta['age_rating_logo'])) {
            return;
        }
        Http::download((string)$meta['age_rating_logo'], $file);
    }

    /** Quand le PKG n'a rien donné (PS5), pochette et fond viennent de la source en ligne. */
    private function fallbackArt(string $tid, array $meta): void
    {
        $cover = atlas_media($tid, 'cover.png');
        if (!is_file($cover) && !empty($meta['cover'])) {
            Http::download((string)$meta['cover'], $cover);
        }
        if (atlas_bg_file($tid) !== '') {
            return;
        }
        // Le fond : l'illustration de la source, sinon sa première capture d'écran.
        $sources = array_values(array_filter([(string)($meta['artwork'] ?? ''), (string)(($meta['screenshots'] ?? [])[0] ?? '')],
            fn($u) => preg_match('#^https://#i', $u) === 1));
        $hero = atlas_media($tid, 'hero.png');
        foreach ($sources as $url) {
            $tmp = atlas_media($tid, 'bg.tmp');
            if (!Http::download($url, $tmp)) {
                continue;
            }
            $bytes = (string)file_get_contents($tmp);
            @unlink($tmp);
            if (self::savePng($bytes, $hero) && atlas_is_wide($hero)) {
                return;
            }
            @unlink($hero);
        }
        // Une capture déjà copiée sur le NAS fait aussi l'affaire.
        $shot1 = atlas_media($tid, 'shot1.jpg');
        if (is_file($shot1) && self::savePng((string)file_get_contents($shot1), $hero) && atlas_is_wide($hero)) {
            return;
        }
        @unlink($hero);
    }

    /** Enregistre une image en PNG (une capture JPEG est convertie quand GD est là). */
    private static function savePng(string $bytes, string $dest): bool
    {
        if (strlen($bytes) < 1000) {
            return false;
        }
        if (str_starts_with($bytes, "\x89PNG")) {
            return file_put_contents($dest, $bytes) !== false;
        }
        if (function_exists('imagecreatefromstring') && function_exists('imagepng')) {
            $im = @imagecreatefromstring($bytes);
            if ($im !== false) {
                $ok = imagepng($im, $dest);
                imagedestroy($im);
                return $ok;
            }
        }
        return false;
    }

    private function saveImages(string $tid, string $kind, array $img): void
    {
        $tid = atlas_safe_id($tid);
        if ($tid === '') {
            return;
        }
        $cover = atlas_media($tid, 'cover.png');
        if (!empty($img['icon']) && ($kind === 'game' || !is_file($cover))) {
            file_put_contents($cover, $img['icon']);
        }
        // Le fond : pic1 sinon pic0, mais seulement une image en largeur.
        $hero = atlas_media($tid, 'hero.png');
        if ($kind === 'game' || !is_file($hero)) {
            foreach (['pic1', 'pic0'] as $k) {
                if (empty($img[$k])) {
                    continue;
                }
                $size = @getimagesizefromstring($img[$k]);
                if ($size && $size[1] > 0 && $size[0] / $size[1] >= 1.4) {
                    file_put_contents($hero, $img[$k]);
                    break;
                }
            }
        }
    }

    private function log(string $line): void
    {
        if ($this->logPath !== '') {
            @file_put_contents($this->logPath, date('Y-m-d H:i:s') . '  ' . $line . "\n", FILE_APPEND | LOCK_EX);
        }
        $this->status['log'][] = date('H:i:s') . '  ' . $line;
        $this->status['log'] = array_slice($this->status['log'], -80);
    }

    private function flush(): void
    {
        atlas_json_write(ATLAS_DATA . self::STATUS_FILE, $this->status);
    }
}
