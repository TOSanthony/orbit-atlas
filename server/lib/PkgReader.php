<?php
declare(strict_types=1);

/**
 * Lit les métadonnées d'un .pkg sans jamais charger le fichier en entier.
 *
 * Ordre d'essai :
 *  0. PKG PS5 (en-tête "FIH") : il embarque un conteneur CNT, lu de la même façon, avec un
 *     param.json (nom, identifiants, version) et icon0 ; méthode reprise de ps5web ;
 *  1. en-tête PKG de type "CNT" (PS4) : table d'entrées, puis PARAM.SFO, icon0, pic0, pic1
 *     (seulement les entrées non chiffrées) ;
 *  2. fichiers voisins dans le même dossier : param.sfo / param.json, icon0.png, pic0.png, pic1.png
 *     (utile pour les PKG PS5 que ce lecteur ne sait pas encore ouvrir) ;
 *  3. pour un PKG que ce lecteur ne sait pas ouvrir (PS5) : l'identifiant de contenu
 *     (UP0000-PPSA00000_00-XXXXXXXXXXXXXXXX) cherché dans les premiers Ko du fichier ;
 *  4. repli sur le nom du fichier (identifiant CUSA/PPSA, mots update / patch / dlc, version).
 */
final class PkgReader
{
    // Identifiants d'entrées du conteneur PKG PS4, à valider sur de vrais fichiers.
    private const ID_PARAM_SFO = 0x1000;
    private const ID_ICON0 = 0x1200;
    private const ID_PIC0 = 0x1220;
    private const ID_PIC1 = 0x1241;
    private const ID_PARAM_JSON = 0x2000; // PS5 : un param.json à la place du param.sfo
    private const MAX_ENTRY_BYTES = 25 * 1024 * 1024;

    public static function read(string $path): array
    {
        $info = [];
        $img = ['icon' => null, 'pic0' => null, 'pic1' => null];
        $format = 'unknown';
        $source = 'filename';
        $magic = '';
        $headerId = [];
        $notes = [];

        $fh = @fopen($path, 'rb');
        if ($fh) {
            $block = fread($fh, 0x1000) ?: '';
            $head = substr($block, 0, 0x40);
            $magic = bin2hex(substr($head, 0, 4));
            if (strlen($head) >= 0x20 && substr($head, 0, 4) === "\x7FCNT") {
                $format = 'ps4-cnt';
                $r = self::readCnt($fh, $head);
                if ($r['sfo']) {
                    $info = self::infoFromSfo($r['sfo']);
                    $source = 'pkg';
                }
                $img = array_replace($img, $r['img']);
                $notes = array_merge($notes, $r['notes'] ?? []);
            } elseif (strlen($block) >= 0xA8 && substr($block, 0, 4) === "\x7FFIH") {
                $format = 'ps5-fih';
                $r = self::readFih($fh, $block);
                if ($r['format']) {
                    $format = $r['format'];
                }
                if ($r['json']) {
                    $info = self::infoFromJson($r['json']);
                    $source = 'pkg';
                } elseif ($r['sfo']) {
                    $info = self::infoFromSfo($r['sfo']);
                    $source = 'pkg';
                }
                if (!empty($r['content_id']) && empty($info['content_id'])) {
                    $headerId = ['content_id' => $r['content_id']];
                    if (preg_match('/(?:CUSA|PPSA)\d{5}/', $r['content_id'], $m)) {
                        $headerId['title_id'] = $m[0];
                    }
                }
                $img = array_replace($img, $r['img']);
                $notes = array_merge($notes, $r['notes'] ?? []);
            } else {
                // Format non lu (PS5) : l'identifiant de contenu est en clair dans l'en-tête.
                $format = 'unreadable:' . $magic;
                if (preg_match('/[A-Z]{2}\d{4}-((?:CUSA|PPSA)\d{5})_\d{2}-[A-Z0-9]{16}/', $block, $m)) {
                    $headerId = ['content_id' => $m[0], 'title_id' => $m[1]];
                    $source = 'header';
                }
            }
            fclose($fh);
        }

        if (!$info) {
            $side = self::readSidecar(dirname($path));
            if ($side['info']) {
                $info = $side['info'];
                $source = 'sidecar';
            }
            foreach ($side['img'] as $k => $v) {
                $img[$k] ??= $v;
            }
        } else {
            $side = self::readSidecar(dirname($path), true);
            foreach ($side['img'] as $k => $v) {
                $img[$k] ??= $v;
            }
        }

        foreach ($headerId as $k => $v) {
            if (empty($info[$k])) {
                $info[$k] = $v;
            }
        }
        $info = self::fillFromFilename($info, basename($path));
        return ['info' => $info, 'img' => $img, 'format' => $format, 'source' => $source, 'magic' => $magic, 'notes' => $notes];
    }

    private static function readCnt($fh, string $head, int $base = 0): array
    {
        $out = ['sfo' => null, 'json' => null, 'img' => [], 'notes' => []];
        $count = unpack('N', substr($head, 0x10, 4))[1];
        $table = unpack('N', substr($head, 0x18, 4))[1];
        if ($count < 1 || $count > 8192 || $table < 0x40) {
            return $out;
        }
        fseek($fh, $base + $table);
        $raw = fread($fh, $count * 32) ?: '';
        for ($i = 0; $i < $count; $i++) {
            $e = substr($raw, $i * 32, 32);
            if (strlen($e) < 24) {
                break;
            }
            $x = unpack('Nid/Nname/Nflags1/Nflags2/Noff/Nsize', $e);
            if (($x['flags1'] & 0x80000000) !== 0 || $x['size'] < 1 || $x['size'] > self::MAX_ENTRY_BYTES) {
                continue; // entrée chiffrée ou démesurée : on ne la lit pas
            }
            $key = match ($x['id']) {
                self::ID_PARAM_SFO => 'sfo',
                self::ID_PARAM_JSON => 'json',
                self::ID_ICON0 => 'icon',
                self::ID_PIC0 => 'pic0',
                self::ID_PIC1 => 'pic1',
                // Autres entrées d'image (PS5 : .dds) : classées d'après leur forme, plus bas.
                default => $x['id'] >= 0x1200 && $x['id'] < 0x1300 ? 'image' : null,
            };
            if ($key === null) {
                continue;
            }
            // Dans un PKG PS5 les décalages sont relatifs au début du CNT embarqué ; on essaie aussi l'absolu.
            $data = null;
            foreach ($base > 0 ? [$base + $x['off'], $x['off']] : [$x['off']] as $start) {
                fseek($fh, $start);
                $d = fread($fh, $x['size']);
                $ok = $d !== false && strlen($d) === $x['size'] && match ($key) {
                    'sfo' => strncmp($d, "\0PSF", 4) === 0,
                    'json' => ltrim($d)[0] ?? '' === '{',
                    default => self::isPng($d) || Dds::isDds($d),
                };
                if ($ok) {
                    $data = $d;
                    break;
                }
            }
            if ($data === null) {
                continue;
            }
            if ($key === 'sfo') {
                $out['sfo'] = Sfo::parse($data);
            } elseif ($key === 'json') {
                $j = json_decode(trim($data, "\0 \r\n\t"), true);
                $out['json'] = is_array($j) ? $j : null;
            } else {
                if (Dds::isDds($data)) {
                    // Pas de .png dans ce PKG : on convertit le .dds.
                    $size = Dds::size($data);
                    $label = sprintf('entrée 0x%x (%s)', $x['id'], $key);
                    $png = Dds::toPng($data);
                    if ($png === null) {
                        $out['notes'][] = sprintf('DDS %s %s : conversion impossible, %s', $label, $size ? $size[0] . 'x' . $size[1] : '?', Dds::$last);
                        continue;
                    }
                    $out['notes'][] = sprintf('DDS %s %s : converti en PNG (%d o)', $label, $size ? $size[0] . 'x' . $size[1] : '?', strlen($png));
                    $data = $png;
                    if ($key === 'image' && $size !== null) {
                        // Carré : la pochette ; large : le fond.
                        $key = abs($size[0] - $size[1]) * 10 < $size[0] ? 'icon' : 'pic1';
                    }
                }
                if ($key === 'image') {
                    $key = 'pic0';
                }
                if (!isset($out['img'][$key]) || $x['id'] === self::ID_ICON0 || $x['id'] === self::ID_PIC1) {
                    $out['img'][$key] = $data;
                }
            }
        }
        return $out;
    }

    /** PKG PS5 : l'en-tête FIH désigne un conteneur CNT embarqué (décalage en 0x58, taille en 0xA0). */
    private static function readFih($fh, string $head): array
    {
        $out = ['format' => '', 'sfo' => null, 'json' => null, 'img' => [], 'content_id' => ''];
        $base = unpack('P', substr($head, 0x58, 8))[1];
        $size = unpack('P', substr($head, 0xA0, 8))[1];
        $fsize = (int)(fstat($fh)['size'] ?? 0);
        if ($base <= 0 || $base >= $fsize || $size < 0x100) {
            return $out;
        }
        fseek($fh, $base);
        $ch = fread($fh, 0x1000) ?: '';
        if (strlen($ch) < 0x100 || substr($ch, 0, 4) !== "\x7FCNT") {
            return $out;
        }
        $out['format'] = 'ps5-fih+cnt';
        $out['content_id'] = rtrim(substr($ch, 0x40, 0x24), "\0 ");
        $r = self::readCnt($fh, $ch, $base);
        return array_replace($out, $r);
    }

    private static function infoFromJson(array $j): array
    {
        $loc = is_array($j['localizedParameters'] ?? null) ? $j['localizedParameters'] : [];
        $lang = $loc['defaultLanguage'] ?? 'en-US';
        $entry = is_array($loc[$lang] ?? null) ? $loc[$lang] : [];
        if (empty($entry['titleName'])) {
            foreach ($loc as $v) {
                if (is_array($v) && !empty($v['titleName'])) {
                    $entry = $v;
                    break;
                }
            }
        }
        // applicationCategoryType : 0 jeu PS5, 1 jeu PS4 sur PS5, 2 contenu additionnel.
        $kind = ($j['applicationCategoryType'] ?? null) === 2 ? 'dlc' : 'game';
        return [
            'title' => trim(str_replace(['™', '®', '©'], '', (string)($entry['titleName'] ?? ''))),
            'title_id' => strtoupper((string)($j['titleId'] ?? '')),
            'content_id' => (string)($j['contentId'] ?? ''),
            'version' => (string)($j['contentVersion'] ?? $j['masterVersion'] ?? ''),
            'firmware' => '',
            'kind' => $kind,
        ];
    }

    private static function infoFromSfo(array $s): array
    {
        $cat = strtolower((string)($s['CATEGORY'] ?? 'gd'));
        $kind = str_starts_with($cat, 'gp') ? 'patch' : (str_starts_with($cat, 'ac') ? 'dlc' : 'game');
        $fw = isset($s['SYSTEM_VER']) && is_int($s['SYSTEM_VER']) ? Sfo::firmware($s['SYSTEM_VER']) : '';
        return [
            'title' => (string)($s['TITLE'] ?? ''),
            'title_id' => strtoupper((string)($s['TITLE_ID'] ?? '')),
            'content_id' => (string)($s['CONTENT_ID'] ?? ''),
            'version' => (string)($s['APP_VER'] ?? $s['VERSION'] ?? ''),
            'firmware' => $fw,
            'kind' => $kind,
        ];
    }

    private static function readSidecar(string $dir, bool $imagesOnly = false): array
    {
        $info = [];
        $img = [];
        foreach (['icon' => 'icon0.png', 'pic0' => 'pic0.png', 'pic1' => 'pic1.png'] as $k => $name) {
            $f = $dir . '/' . $name;
            if (is_file($f) && filesize($f) < self::MAX_ENTRY_BYTES) {
                $d = file_get_contents($f);
                if ($d !== false && self::isPng($d)) {
                    $img[$k] = $d;
                }
            } elseif (is_file($dd = $dir . '/' . substr($name, 0, -4) . '.dds') && filesize($dd) < self::MAX_ENTRY_BYTES) {
                $png = Dds::toPng((string)file_get_contents($dd));
                if ($png !== null) {
                    $img[$k] = $png;
                }
            }
        }
        if ($imagesOnly) {
            return ['info' => [], 'img' => $img];
        }
        $sfo = $dir . '/param.sfo';
        $json = $dir . '/param.json';
        if (is_file($sfo) && ($s = Sfo::parse((string)file_get_contents($sfo)))) {
            $info = self::infoFromSfo($s);
        } elseif (is_file($json) && ($j = json_decode((string)file_get_contents($json), true)) && is_array($j)) {
            $lang = $j['localizedParameters']['defaultLanguage'] ?? 'en-US';
            $info = [
                'title' => (string)($j['localizedParameters'][$lang]['titleName'] ?? ''),
                'title_id' => strtoupper((string)($j['titleId'] ?? '')),
                'content_id' => (string)($j['contentId'] ?? ''),
                'version' => (string)($j['contentVersion'] ?? ''),
                'firmware' => '',
                'kind' => 'game',
            ];
        }
        return ['info' => $info, 'img' => $img];
    }

    public static function fillFromFilename(array $info, string $file): array
    {
        $base = preg_replace('/\.pkg$/i', '', $file) ?? $file;
        if (empty($info['title_id']) && preg_match('/(?<![A-Z0-9])((?:CUSA|PPSA|PCJS|PCAS|PCSB|PCSE|PCSF)\d{5})(?!\d)/i', $base, $m)) {
            $info['title_id'] = strtoupper($m[1]);
        }
        if (empty($info['title'])) {
            $info['title'] = self::cleanTitle($base);
        }
        if (empty($info['version'])) {
            if (preg_match('/\((\d{2}\.\d{3}\.\d{3})\)/', $base, $m)) {
                $info['version'] = $m[1];
            } elseif (preg_match('/-A(\d{2})(\d{2})-V\d{4}/i', $base, $m)) {
                $info['version'] = $m[1] . '.' . $m[2];
            } elseif (preg_match('/(?<![\d.])v?(\d{1,2}\.\d{2})(?![\d])/i', $base, $m)) {
                $info['version'] = $m[1];
            }
        }
        if (empty($info['kind'])) {
            $info['kind'] = self::kindFromName($base);
        }
        if (empty($info['title_id'])) {
            // Dernier recours : un identifiant stable dérivé du titre.
            $info['title_id'] = 'X' . strtoupper(substr(sha1(strtolower((string)$info['title'])), 0, 8));
        }
        foreach (['content_id', 'version', 'firmware'] as $k) {
            $info[$k] ??= '';
        }
        return $info;
    }

    /**
     * Ce que dit l'emplacement du fichier : un dossier games / updates / dlc / apps, et
     * PS4 ou PS5, n'importe où dans le chemin relatif. Le dossier le plus proche du fichier gagne.
     *
     * @return array{kind:?string,platform:?string}
     */
    public static function folderHint(string $rel): array
    {
        $kinds = ['games' => 'game', 'game' => 'game', 'jeux' => 'game', 'updates' => 'patch', 'update' => 'patch',
            'patches' => 'patch', 'patch' => 'patch', 'maj' => 'patch', 'dlc' => 'dlc', 'dlcs' => 'dlc',
            'apps' => 'app', 'app' => 'app', 'applications' => 'app'];
        $parts = array_slice(preg_split('#[\\/]+#', trim($rel, '/\\')) ?: [], 0, -1);
        $kind = null;
        $platform = null;
        foreach (array_reverse($parts) as $seg) {
            $k = strtolower(trim($seg));
            $kind ??= $kinds[$k] ?? null;
            if ($platform === null && ($k === 'ps4' || $k === 'ps5')) {
                $platform = strtoupper($k);
            }
        }
        return ['kind' => $kind, 'platform' => $platform];
    }

    /** Mise à jour, DLC ou jeu d'après les mots du nom de fichier (quand le PKG ne se lit pas). */
    public static function kindFromName(string $base): string
    {
        if (preg_match('/(?<![a-z])(update|patch|upd|maj|hotfix)(?![a-z])/i', $base)) {
            return 'patch';
        }
        if (preg_match('/(?<![a-z])(dlc|add-?on|addon|season[ _.-]?pass|expansion)(?![a-z])/i', $base)) {
            return 'dlc';
        }
        return 'game';
    }

    /** Titre lisible tiré d'un nom de fichier de PKG. */
    public static function cleanTitle(string $base): string
    {
        $t = str_replace(['™', '®', '©'], '', $base);
        if (preg_match('/^\[([^\]]+)\]\s*-\s*\[(?:CUSA|PPSA)\d{5}\]/i', $t, $m)) {
            $t = $m[1]; // « [Titre]-[PPSA01234] »
        }
        $t = preg_replace('/\[[^\]]*\]|\([^)]*\)/', ' ', $t) ?? $t;
        $t = preg_replace('/(?<![A-Z0-9])[A-Z]{2}\d{4}-(?:CUSA|PPSA)\d{5}_\d{2}-[A-Z0-9]{16}(?![A-Z0-9])/', ' ', $t) ?? $t;
        $t = preg_replace('/(?<![A-Z0-9])(?:CUSA|PPSA)\d{5}(?!\d)|-A\d{4}-V\d{4}|\bv?\d+\.\d+\b/i', ' ', $t) ?? $t;
        $t = preg_replace('/\b(?:PS[45]|FPKG|FFPKG|BACKPORT|DUPLEX|PKG|update|patch|dlc|USA|EUR|JPN|MULTI\d*)\b/i', ' ', $t) ?? $t;
        $t = preg_replace('/[_.\-]+/', ' ', $t) ?? $t;
        $t = trim(preg_replace('/\s+/', ' ', $t) ?? $t);
        return $t !== '' ? $t : $base;
    }

    /**
     * Un dossier « PPSA01234 - Titre » ou « [Titre]-[PPSA01234] » dit à quel jeu appartient le PKG
     * (le plus proche du fichier l'emporte). @return array{title_id?:string,title?:string}
     */
    public static function folderInfo(string $rel): array
    {
        $parts = array_slice(preg_split('#[\\/]+#', trim($rel, '/\\')) ?: [], 0, -1);
        foreach (array_reverse($parts) as $seg) {
            $seg = trim(str_replace(['™', '®', '©'], '', $seg));
            if (preg_match('/^((?:CUSA|PPSA)\d{5})\s*[-–]\s*(.+)$/i', $seg, $m)) {
                return ['title_id' => strtoupper($m[1]), 'title' => trim($m[2])];
            }
            if (preg_match('/^\[(.+?)\]\s*-\s*\[((?:CUSA|PPSA)\d{5})\]$/i', $seg, $m)) {
                return ['title_id' => strtoupper($m[2]), 'title' => trim($m[1])];
            }
        }
        return [];
    }

    private static function isPng(string $d): bool
    {
        return strncmp($d, "\x89PNG\r\n\x1a\n", 8) === 0;
    }
}
