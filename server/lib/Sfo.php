<?php
declare(strict_types=1);

/** Lecteur de PARAM.SFO (format ouvert, little-endian). */
final class Sfo
{
    public static function parse(string $bin): ?array
    {
        if (strlen($bin) < 20 || substr($bin, 0, 4) !== "\0PSF") {
            return null;
        }
        $h = unpack('Vver/Vkeys/Vdata/Vcount', substr($bin, 4, 16));
        $count = min((int)$h['count'], 512);
        $out = [];
        for ($i = 0; $i < $count; $i++) {
            $e = substr($bin, 20 + $i * 16, 16);
            if (strlen($e) < 16) {
                break;
            }
            $x = unpack('vkoff/vfmt/Vlen/Vmax/Vdoff', $e);
            $ks = (int)$h['keys'] + (int)$x['koff'];
            $ke = strpos($bin, "\0", $ks);
            if ($ke === false) {
                continue;
            }
            $key = substr($bin, $ks, $ke - $ks);
            $raw = substr($bin, (int)$h['data'] + (int)$x['doff'], (int)$x['len']);
            if ($x['fmt'] === 0x0404) {
                $out[$key] = strlen($raw) >= 4 ? unpack('V', $raw)[1] : 0;
            } else {
                $out[$key] = rtrim($raw, "\0");
            }
        }
        return $out;
    }

    /** 0x05050000 -> "5.05" */
    public static function firmware(int $v): string
    {
        return sprintf('%x.%02x', ($v >> 24) & 0xFF, ($v >> 16) & 0xFF);
    }
}
