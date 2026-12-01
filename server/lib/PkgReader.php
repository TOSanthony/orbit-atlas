<?php
declare(strict_types=1);

/**
 * Lit les métadonnées d'un .pkg sans jamais charger le fichier en entier.
 *
 * Ordre d'essai :
 *  1. en-tête PKG de type "CNT" (PS4) : table d'entrées, puis PARAM.SFO, icon0, pic0, pic1
 *     (seulement les entrées non chiffrées) ;
 *  2. fichiers voisins dans le même dossier : param.sfo / param.json, icon0.png, pic0.png, pic1.png
 *     (utile pour les PKG PS5 que ce lecteur ne sait pas encore ouvrir) ;
 *  3. repli sur le nom du fichier (identifiant CUSA/PPSA et mots update / dlc).
 */
final class PkgReader
{
    // Identifiants d'entrées du conteneur PKG PS4, à valider sur de vrais fichiers.
    private const ID_PARAM_SFO = 0x1000;
    private const ID_ICON0 = 0x1200;
    private const ID_PIC0 = 0x1220;
    private const ID_PIC1 = 0x1241;
    private const MAX_ENTRY_BYTES = 25 * 1024 * 1024;

    public static function read(string $path): array
    {
        $info = [];
        $img = ['icon' => null, 'pic0' => null, 'pic1' => null];
        $format = 'unknown';
        $source = 'filename';

        $fh = @fopen($path, 'rb');
        if ($fh) {
            $head = fread($fh, 0x40) ?: '';
            if (strlen($head) >= 0x20 && substr($head, 0, 4) === "\x7FCNT") {
                $format = 'ps4-cnt';
                $r = self::readCnt($fh, $head);
                if ($r['sfo']) {
                    $info = self::infoFromSfo($r['sfo']);
                    $source = 'pkg';
                }
                $img = array_replace($img, $r['img']);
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

        $info = self::fillFromFilename($info, basename($path));
        return ['info' => $info, 'img' => $img, 'format' => $format, 'source' => $source];
    }

    private static function readCnt($fh, string $head): array
    {
        $out = ['sfo' => null, 'img' => []];
        $count = unpack('N', substr($head, 0x10, 4))[1];
        $table = unpack('N', substr($head, 0x18, 4))[1];
        if ($count < 1 || $count > 8192 || $table < 0x40) {
            return $out;
        }
        fseek($fh, $table);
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
                self::ID_ICON0 => 'icon',
                self::ID_PIC0 => 'pic0',
                self::ID_PIC1 => 'pic1',
                default => null,
            };
            if ($key === null) {
                continue;
            }
            fseek($fh, $x['off']);
            $data = fread($fh, $x['size']);
            if ($data === false || strlen($data) !== $x['size']) {
                continue;
            }
            if ($key === 'sfo') {
                $out['sfo'] = Sfo::parse($data);
            } elseif (self::isPng($data)) {
                $out['img'][$key] = $data;
            }
        }
        return $out;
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

    private static function fillFromFilename(array $info, string $file): array
    {
        $base = preg_replace('/\.pkg$/i', '', $file) ?? $file;
        if (empty($info['title_id']) && preg_match('/\b((?:CUSA|PPSA|PCJS|PCAS|PCSB|PCSE|PCSF)\d{5})\b/i', $base, $m)) {
            $info['title_id'] = strtoupper($m[1]);
        }
        if (empty($info['title'])) {
            $t = preg_replace('/\[[^\]]*\]|\([^)]*\)/', ' ', $base) ?? $base;
            $t = preg_replace('/\b(?:CUSA|PPSA)\d{5}\b|\bv?\d+\.\d+\b|[_\.]+/i', ' ', $t) ?? $t;
            $info['title'] = trim(preg_replace('/\s+/', ' ', $t) ?? $t) ?: $base;
        }
        if (empty($info['kind'])) {
            $info['kind'] = preg_match('/\b(update|patch)\b/i', $base) ? 'patch' : (preg_match('/\bdlc\b/i', $base) ? 'dlc' : 'game');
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

    private static function isPng(string $d): bool
    {
        return strncmp($d, "\x89PNG\r\n\x1a\n", 8) === 0;
    }
}
