<?php
declare(strict_types=1);

/** Parcourt le dossier de jeux, lit les PKG, interroge IGDB/RAWG, écrit data/catalog.json. */
final class Scanner
{
    private array $status = [];
    private const STATUS_FILE = '/scan_status.json';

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
        $this->flush();
        try {
            $this->doRun($full);
            $this->status['state'] = 'done';
            $this->status['phase'] = 'Terminé';
        } catch (Throwable $e) {
            $this->status['state'] = 'error';
            $this->log('ERREUR : ' . $e->getMessage());
        } finally {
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
            if ($c && ($c['v'] ?? 0) === 2 && $c['size'] === $size && $c['mtime'] === $mtime) {
                $info = $c['info'];
            } else {
                $r = PkgReader::read($abs);
                $info = $r['info'];
                $info['format'] = $r['format'];
                $info['source'] = $r['source'];
                $info['magic'] = $r['magic'] ?? '';
                $this->saveImages($info['title_id'], $info['kind'], $r['img']);
                $this->log('Lu : ' . $rel . ' (' . $info['title_id'] . ', ' . $info['kind'] . ', ' . $r['source'] . ', ' . $r['format'] . ')');
            }
            $newCache[$rel] = ['v' => 2, 'size' => $size, 'mtime' => $mtime, 'info' => $info];
            $id = substr(sha1($rel), 0, 16);
            $index[$id] = $rel;
            $entries[] = ['id' => $id, 'rel' => $rel, 'size' => $size, 'info' => $info];
            $this->status['done']++;
            $this->flush();
        }
        atlas_json_write($cacheFile, $newCache);
        atlas_json_write(ATLAS_DATA . '/index.json', $index);

        // Regroupement par TITLE_ID
        $games = [];
        foreach ($entries as $e) {
            $tid = atlas_safe_id($e['info']['title_id']);
            $g = &$games[$tid];
            $g ??= ['title_id' => $tid, 'title' => '', 'files' => []];
            if ($e['info']['kind'] === 'game' || $g['title'] === '') {
                $g['title'] = $e['info']['title'];
            }
            $g['files'][] = [
                'id' => $e['id'],
                'kind' => $e['info']['kind'],
                'title' => $e['info']['title'],
                'name' => basename($e['rel']),
                'version' => $e['info']['version'],
                'firmware' => $e['info']['firmware'],
                'content_id' => $e['info']['content_id'],
                'size' => $e['size'],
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
        $order = ['game' => 0, 'patch' => 1, 'dlc' => 2];
        foreach ($games as $tid => $g) {
            $this->status['current'] = $g['title'];
            $meta = $provider ? $this->metaFor($provider, $tid, $g['title'], $full) : null;
            if ($meta) {
                $sources[$meta['source']] = true;
                $meta['screenshots'] = $this->maybeCacheShots($tid, $meta['screenshots'] ?? []);
            }
            usort($g['files'], fn($a, $b) => [$order[$a['kind']] ?? 9, $b['version']] <=> [$order[$b['kind']] ?? 9, $a['version']]);
            $media = ATLAS_DATA . '/media/' . $tid;
            $has = fn(string $f): bool => is_file($media . '/' . $f);
            $out[] = [
                'id' => $tid,
                'title_id' => $tid,
                'title' => $g['title'],
                'icon' => $has('icon0.png') ? 'api.php?r=img&id=' . $tid . '&k=icon' : null,
                'background' => ($has('pic1.png') || $has('pic0.png')) ? 'api.php?r=img&id=' . $tid . '&k=bg' : null,
                'description' => $meta['summary'] ?? '',
                'release_date' => $meta['release_date'] ?? '',
                'genres' => $meta['genres'] ?? [],
                'modes' => $meta['modes'] ?? [],
                'developers' => $meta['developers'] ?? [],
                'publishers' => $meta['publishers'] ?? [],
                'rating' => $meta['rating'] ?? null,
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
        usort($out, fn($a, $b) => strcasecmp($a['title'], $b['title']));

        atlas_json_write(ATLAS_DATA . '/catalog.json', [
            'schema' => 1,
            'generated_at' => gmdate('c'),
            'server' => ['name' => $this->cfg['site_name'], 'version' => ATLAS_VERSION],
            'sources' => array_keys($sources),
            'games' => $out,
        ]);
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
        atlas_json_write($f, $m);
        $this->log('Infos trouvées : ' . $title . ' → ' . ($m['name'] ?? '?'));
        return $m;
    }

    private function maybeCacheShots(string $tid, array $urls): array
    {
        if (!$this->cfg['cache_screenshots'] || !$urls) {
            return $urls;
        }
        $dir = ATLAS_DATA . '/media/' . $tid;
        @mkdir($dir, 0775, true);
        $out = [];
        foreach (array_slice($urls, 0, 8) as $i => $u) {
            $n = $i + 1;
            $file = $dir . '/shot' . $n . '.jpg';
            if (is_file($file) || Http::download($u, $file)) {
                $out[] = 'api.php?r=img&id=' . $tid . '&k=shot' . $n;
            } else {
                $out[] = $u;
            }
        }
        return $out;
    }

    private function saveImages(string $tid, string $kind, array $img): void
    {
        $tid = atlas_safe_id($tid);
        if ($tid === '') {
            return;
        }
        $dir = ATLAS_DATA . '/media/' . $tid;
        @mkdir($dir, 0775, true);
        $names = ['icon' => 'icon0.png', 'pic0' => 'pic0.png', 'pic1' => 'pic1.png'];
        foreach ($names as $k => $name) {
            if (!empty($img[$k]) && ($kind === 'game' || !is_file($dir . '/' . $name))) {
                file_put_contents($dir . '/' . $name, $img[$k]);
            }
        }
    }

    private function log(string $line): void
    {
        $this->status['log'][] = date('H:i:s') . '  ' . $line;
        $this->status['log'] = array_slice($this->status['log'], -80);
    }

    private function flush(): void
    {
        atlas_json_write(ATLAS_DATA . self::STATUS_FILE, $this->status);
    }
}
