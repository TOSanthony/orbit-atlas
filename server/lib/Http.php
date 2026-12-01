<?php
declare(strict_types=1);

/** Petit client HTTP (curl si dispo, sinon flux PHP). */
final class Http
{
    /** @return array{0:int,1:string} [code HTTP, corps] ; code 0 = échec réseau */
    public static function request(string $method, string $url, array $headers = [], ?string $body = null, int $timeout = 20): array
    {
        if (function_exists('curl_init')) {
            $ch = curl_init($url);
            curl_setopt_array($ch, [
                CURLOPT_RETURNTRANSFER => true,
                CURLOPT_FOLLOWLOCATION => true,
                CURLOPT_MAXREDIRS => 3,
                CURLOPT_TIMEOUT => $timeout,
                CURLOPT_CONNECTTIMEOUT => 10,
                CURLOPT_CUSTOMREQUEST => $method,
                CURLOPT_HTTPHEADER => $headers,
                CURLOPT_USERAGENT => 'OrbitAtlas/' . ATLAS_VERSION,
            ]);
            if ($body !== null) {
                curl_setopt($ch, CURLOPT_POSTFIELDS, $body);
            }
            $res = curl_exec($ch);
            $code = (int)curl_getinfo($ch, CURLINFO_RESPONSE_CODE);
            curl_close($ch);
            return $res === false ? [0, ''] : [$code, (string)$res];
        }
        $ctx = stream_context_create(['http' => [
            'method' => $method,
            'header' => implode("\r\n", $headers),
            'content' => $body ?? '',
            'timeout' => $timeout,
            'ignore_errors' => true,
            'user_agent' => 'OrbitAtlas/' . ATLAS_VERSION,
        ]]);
        $res = @file_get_contents($url, false, $ctx);
        $code = 0;
        foreach ($http_response_header ?? [] as $line) {
            if (preg_match('#^HTTP/\S+\s+(\d{3})#', $line, $m)) {
                $code = (int)$m[1];
            }
        }
        return $res === false ? [0, ''] : [$code, $res];
    }

    public static function getJson(string $url, array $headers = []): ?array
    {
        [$code, $body] = self::request('GET', $url, $headers);
        if ($code < 200 || $code >= 300) {
            return null;
        }
        $j = json_decode($body, true);
        return is_array($j) ? $j : null;
    }

    public static function download(string $url, string $dest, int $maxBytes = 15728640): bool
    {
        [$code, $body] = self::request('GET', $url, [], null, 30);
        if ($code !== 200 || $body === '' || strlen($body) > $maxBytes) {
            return false;
        }
        return file_put_contents($dest, $body) !== false;
    }

    /** Score 0..100 de ressemblance entre deux titres. */
    public static function similarity(string $a, string $b): float
    {
        $n = static fn(string $s): string => trim(preg_replace('/[^a-z0-9]+/', ' ', strtolower(iconv('UTF-8', 'ASCII//TRANSLIT//IGNORE', $s) ?: $s)) ?? '');
        $a = $n($a);
        $b = $n($b);
        if ($a === '' || $b === '') {
            return 0.0;
        }
        if ($a === $b) {
            return 100.0;
        }
        similar_text($a, $b, $pct);
        return (float)$pct;
    }

    public static function searchTerm(string $title): string
    {
        $t = str_replace(['™', '®', '©', '℠'], '', $title);
        $t = preg_replace('/[:\-–—_]+/', ' ', $t) ?? $t;
        return trim(preg_replace('/\s+/', ' ', $t) ?? $t);
    }
}
