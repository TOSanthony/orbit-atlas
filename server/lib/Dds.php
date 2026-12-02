<?php
declare(strict_types=1);

/**
 * Convertit une image DDS (certains PKG PS5 n'ont pas de pic0/pic1.png mais des .dds) en PNG.
 * Gère DXT1/3/5 (BC1/2/3), BC4/BC5 et les formats non compressés 24/32 bits, avec GD.
 * Les formats que GD ne sait pas décoder (BC7…) passent par ImageMagick s'il est installé.
 */
final class Dds
{
    /** Pourquoi la dernière conversion a échoué (pour le journal du scan). */
    public static string $last = '';

    public static function isDds(string $d): bool
    {
        return strlen($d) > 128 && strncmp($d, 'DDS ', 4) === 0;
    }

    /** [largeur, hauteur] sans décoder, ou null. */
    public static function size(string $d): ?array
    {
        if (!self::isDds($d)) {
            return null;
        }
        $h = unpack('Vh/Vw', substr($d, 12, 8));
        return [(int)$h['w'], (int)$h['h']];
    }

    public static function toPng(string $d): ?string
    {
        self::$last = '';
        if (!self::isDds($d) || !function_exists('imagecreatetruecolor')) {
            self::$last = 'GD absent';
            return null;
        }
        $png = self::decode($d);
        if ($png !== null) {
            return $png;
        }
        $png = self::viaImageMagick($d);
        if ($png === null) {
            $fourcc = substr($d, 84, 4);
            $dx = $fourcc === 'DX10' ? ' dxgi=' . unpack('V', substr($d, 128, 4))[1] : '';
            self::$last = 'format non géré (fourcc=' . preg_replace('/[^\x20-\x7e]/', '?', $fourcc) . $dx . ') et ImageMagick indisponible ou en échec';
        }
        return $png;
    }

    private static function decode(string $d): ?string
    {
        $h = unpack('Vh/Vw', substr($d, 12, 8));
        $w = (int)$h['w'];
        $ht = (int)$h['h'];
        if ($w < 1 || $ht < 1 || $w > 8192 || $ht > 8192) {
            return null;
        }
        $pf = unpack('Vflags/a4fourcc/Vbits/Vrm/Vgm/Vbm/Vam', substr($d, 80, 28));
        $fourcc = $pf['fourcc'];
        $off = 128;
        $kind = '';
        if ($fourcc === 'DX10') {
            $dx = unpack('Vfmt', substr($d, 128, 4))['fmt'];
            $off = 148;
            $kind = match (true) {
                $dx >= 70 && $dx <= 72 => 'bc1',
                $dx >= 73 && $dx <= 75 => 'bc2',
                $dx >= 76 && $dx <= 78 => 'bc3',
                $dx >= 79 && $dx <= 81 => 'bc4',
                $dx >= 82 && $dx <= 84 => 'bc5',
                $dx === 28 || $dx === 29 => 'rgba',
                $dx === 87 || $dx === 91 => 'bgra',
                default => '',
            };
        } else {
            $kind = match ($fourcc) {
                'DXT1' => 'bc1',
                'DXT2', 'DXT3' => 'bc2',
                'DXT4', 'DXT5' => 'bc3',
                'ATI1', 'BC4U' => 'bc4',
                'ATI2', 'BC5U' => 'bc5',
                default => '',
            };
            if ($kind === '' && ($pf['flags'] & 0x40) !== 0 && in_array($pf['bits'], [24, 32], true)) {
                $kind = 'masks';
            }
        }
        if ($kind === '') {
            return null;
        }
        $img = imagecreatetruecolor($w, $ht);
        imagealphablending($img, false);
        imagesavealpha($img, true);
        if (str_starts_with($kind, 'bc')) {
            $block = in_array($kind, ['bc1', 'bc4'], true) ? 8 : 16;
            $bw = intdiv($w + 3, 4);
            $bh = intdiv($ht + 3, 4);
            if (strlen($d) < $off + $bw * $bh * $block) {
                return null;
            }
            for ($by = 0; $by < $bh; $by++) {
                for ($bx = 0; $bx < $bw; $bx++) {
                    $p = $off + ($by * $bw + $bx) * $block;
                    $px = self::block($kind, substr($d, $p, $block));
                    for ($i = 0; $i < 16; $i++) {
                        $x = $bx * 4 + ($i & 3);
                        $y = $by * 4 + ($i >> 2);
                        if ($x < $w && $y < $ht) {
                            imagesetpixel($img, $x, $y, $px[$i]);
                        }
                    }
                }
            }
        } else {
            $bytes = $kind === 'masks' ? intdiv($pf['bits'], 8) : 4;
            if (strlen($d) < $off + $w * $ht * $bytes) {
                return null;
            }
            for ($y = 0; $y < $ht; $y++) {
                for ($x = 0; $x < $w; $x++) {
                    $q = $off + ($y * $w + $x) * $bytes;
                    $v = $bytes === 4 ? unpack('V', substr($d, $q, 4))[1] : unpack('V', substr($d, $q, 3) . "\0")[1];
                    if ($kind === 'rgba') {
                        [$r, $g, $b, $a] = [$v & 255, ($v >> 8) & 255, ($v >> 16) & 255, ($v >> 24) & 255];
                    } elseif ($kind === 'bgra') {
                        [$b, $g, $r, $a] = [$v & 255, ($v >> 8) & 255, ($v >> 16) & 255, ($v >> 24) & 255];
                    } else {
                        $r = self::mask($v, (int)$pf['rm']);
                        $g = self::mask($v, (int)$pf['gm']);
                        $b = self::mask($v, (int)$pf['bm']);
                        $a = ($pf['flags'] & 1) !== 0 ? self::mask($v, (int)$pf['am']) : 255;
                    }
                    imagesetpixel($img, $x, $y, self::color($r, $g, $b, $a));
                }
            }
        }
        ob_start();
        imagepng($img);
        $png = (string)ob_get_clean();
        imagedestroy($img);
        return $png !== '' ? $png : null;
    }

    private static function mask(int $v, int $m): int
    {
        if ($m === 0) {
            return 255;
        }
        $shift = 0;
        while ((($m >> $shift) & 1) === 0) {
            $shift++;
        }
        $max = $m >> $shift;
        return (int)round((($v & $m) >> $shift) * 255 / $max);
    }

    /** GD : alpha 0 opaque … 127 transparent. */
    private static function color(int $r, int $g, int $b, int $a): int
    {
        return ((127 - ($a >> 1)) << 24) | ($r << 16) | ($g << 8) | $b;
    }

    private static function rgb565(int $c): array
    {
        return [(($c >> 11) & 31) * 255 / 31, (($c >> 5) & 63) * 255 / 63, ($c & 31) * 255 / 31];
    }

    /** @return int[] 16 couleurs GD, ligne par ligne. */
    private static function block(string $kind, string $b): array
    {
        $out = array_fill(0, 16, 0);
        if ($kind === 'bc4' || $kind === 'bc5') {
            $ch = [self::alphaRamp(substr($b, 0, 8))];
            if ($kind === 'bc5') {
                $ch[] = self::alphaRamp(substr($b, 8, 8));
            }
            for ($i = 0; $i < 16; $i++) {
                $r = $ch[0][$i];
                $g = $kind === 'bc5' ? $ch[1][$i] : $r;
                $out[$i] = self::color($r, $g, $kind === 'bc5' ? 0 : $r, 255);
            }
            return $out;
        }
        $alpha = null;
        $cb = $b;
        if ($kind === 'bc2') {
            $alpha = [];
            for ($i = 0; $i < 16; $i++) {
                $n = (ord($b[$i >> 1]) >> (($i & 1) * 4)) & 15;
                $alpha[$i] = $n * 17;
            }
            $cb = substr($b, 8, 8);
        } elseif ($kind === 'bc3') {
            $alpha = self::alphaRamp(substr($b, 0, 8));
            $cb = substr($b, 8, 8);
        }
        $e = unpack('v2c/Vbits', $cb);
        $c0 = self::rgb565($e['c1']);
        $c1 = self::rgb565($e['c2']);
        $pal = [$c0, $c1];
        if ($e['c1'] > $e['c2'] || $kind !== 'bc1') {
            $pal[] = [(2 * $c0[0] + $c1[0]) / 3, (2 * $c0[1] + $c1[1]) / 3, (2 * $c0[2] + $c1[2]) / 3];
            $pal[] = [($c0[0] + 2 * $c1[0]) / 3, ($c0[1] + 2 * $c1[1]) / 3, ($c0[2] + 2 * $c1[2]) / 3];
            $clear = -1;
        } else {
            $pal[] = [($c0[0] + $c1[0]) / 2, ($c0[1] + $c1[1]) / 2, ($c0[2] + $c1[2]) / 2];
            $pal[] = [0, 0, 0];
            $clear = 3;
        }
        for ($i = 0; $i < 16; $i++) {
            $s = ($e['bits'] >> (2 * $i)) & 3;
            $a = $alpha[$i] ?? ($s === $clear ? 0 : 255);
            $out[$i] = self::color((int)round($pal[$s][0]), (int)round($pal[$s][1]), (int)round($pal[$s][2]), (int)$a);
        }
        return $out;
    }

    /** Les 16 valeurs d'un bloc d'alpha (BC3) ou de canal (BC4/BC5). */
    private static function alphaRamp(string $b): array
    {
        $a0 = ord($b[0]);
        $a1 = ord($b[1]);
        $t = [$a0, $a1];
        if ($a0 > $a1) {
            for ($i = 1; $i <= 6; $i++) {
                $t[] = (int)round(((7 - $i) * $a0 + $i * $a1) / 7);
            }
        } else {
            for ($i = 1; $i <= 4; $i++) {
                $t[] = (int)round(((5 - $i) * $a0 + $i * $a1) / 5);
            }
            $t[] = 0;
            $t[] = 255;
        }
        $bits = 0;
        for ($i = 0; $i < 6; $i++) {
            $bits |= ord($b[2 + $i]) << (8 * $i);
        }
        $out = [];
        for ($i = 0; $i < 16; $i++) {
            $out[$i] = $t[($bits >> (3 * $i)) & 7];
        }
        return $out;
    }

    private static function viaImageMagick(string $d): ?string
    {
        if (!function_exists('proc_open')) {
            return null;
        }
        foreach (['magick', 'convert'] as $bin) {
            $p = @proc_open([$bin, 'dds:-', 'png:-'], [0 => ['pipe', 'r'], 1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes);
            if (!is_resource($p)) {
                continue;
            }
            fwrite($pipes[0], $d);
            fclose($pipes[0]);
            $png = (string)stream_get_contents($pipes[1]);
            fclose($pipes[1]);
            fclose($pipes[2]);
            if (proc_close($p) === 0 && strncmp($png, "\x89PNG", 4) === 0) {
                return $png;
            }
        }
        return null;
    }
}
