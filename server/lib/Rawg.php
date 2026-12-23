<?php
declare(strict_types=1);

/**
 * RAWG. On ne garde que les captures, les vidéos et les infos texte.
 * RAWG impose de citer la source quand ses données sont affichées : le site le fait en pied de page.
 */
final class Rawg
{
    private const BASE = 'https://api.rawg.io/api';

    // RAWG only ever gives one rating, its own "esrb_rating" field (slug + name) — no PEGI,
    // no content descriptors. Mapped to the same label/icon scheme Igdb.php uses (same
    // publicly hosted IGDB badge images, so the app's existing age-rating badge/caching
    // code works unchanged whichever provider found the game).
    private const ESRB_RATINGS = [
        'rating-pending' => ['ESRB RP', 'esrb/esrb_rp'],
        'everyone' => ['ESRB E', 'esrb/esrb_e'],
        'everyone-10-plus' => ['ESRB E10+', 'esrb/esrb_e10'],
        'teen' => ['ESRB T', 'esrb/esrb_t'],
        'mature' => ['ESRB M', 'esrb/esrb_m'],
        'adults-only' => ['ESRB AO', 'esrb/esrb_ao'],
    ];

    public function __construct(private string $key)
    {
    }

    public function available(): bool
    {
        return $this->key !== '';
    }

    public function lookup(string $title): ?array
    {
        $k = 'key=' . rawurlencode($this->key);
        $variants = Http::titleVariants($title);
        $list = [];
        foreach ($variants as $variant) {
            [$code, $body] = Http::request('GET', self::BASE . '/games?' . $k . '&page_size=8&search_precise=true&search=' . rawurlencode($variant));
            if ($code === 0) {
                throw new RuntimeException('RAWG : réseau injoignable.');
            }
            if ($code === 401 || $code === 403) {
                throw new RuntimeException('RAWG : clé API refusée.');
            }
            $j = json_decode($body, true);
            $found = $code === 200 ? ($j['results'] ?? []) : [];
            $exact = false;
            foreach ($found as $g) {
                $list[$g['id'] ?? count($list)] = $g;
                $exact = $exact || Http::similarity($variant, (string)($g['name'] ?? '')) >= 100;
            }
            if ($exact) {
                break;
            }
        }
        if (!$list) {
            return null;
        }
        $best = null;
        $bestScore = 0.0;
        foreach ($list as $g) {
            $s = 0.0;
            foreach ($variants as $v) {
                $s = max($s, Http::similarity($v, (string)($g['name'] ?? '')));
            }
            foreach ($g['platforms'] ?? [] as $p) {
                $slug = $p['platform']['slug'] ?? '';
                if ($slug === 'playstation5' || $slug === 'playstation4') {
                    $s += 8;
                    break;
                }
            }
            if ($s > $bestScore) {
                $bestScore = $s;
                $best = $g;
            }
        }
        if (!$best || $bestScore < 60) {
            return null;
        }
        $id = (int)$best['id'];
        $d = Http::getJson(self::BASE . '/games/' . $id . '?' . $k) ?? [];
        $shotsJ = Http::getJson(self::BASE . '/games/' . $id . '/screenshots?' . $k) ?? [];
        $moviesJ = Http::getJson(self::BASE . '/games/' . $id . '/movies?' . $k) ?? [];

        $shots = [];
        foreach ($shotsJ['results'] ?? [] as $s) {
            if (!empty($s['image'])) {
                $shots[] = $s['image'];
            }
        }
        $videos = [];
        foreach ($moviesJ['results'] ?? [] as $m) {
            $u = $m['data']['max'] ?? ($m['data']['480'] ?? null);
            if ($u) {
                $videos[] = ['site' => 'mp4', 'id' => (string)($m['id'] ?? ''), 'name' => $m['name'] ?? 'Vidéo', 'url' => $u];
            }
        }
        $names = static fn(array $a): array => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $a)));
        // RAWG gives at most one rating, its own "esrb_rating" (no PEGI, no descriptors).
        $ageRating = null;
        $ageRatingLogo = null;
        $slug = (string)($d['esrb_rating']['slug'] ?? '');
        if (isset(self::ESRB_RATINGS[$slug])) {
            [$ageRating, $iconSlug] = self::ESRB_RATINGS[$slug];
            $ageRatingLogo = 'https://www.igdb.com/icons/rating_icons/' . $iconSlug . '.png';
        }
        return [
            'source' => 'rawg',
            'source_id' => $id,
            'name' => $best['name'] ?? '',
            'summary' => $d['description_raw'] ?? '',
            'release_date' => $d['released'] ?? '',
            'genres' => $names($d['genres'] ?? []),
            'modes' => [],
            'developers' => $names($d['developers'] ?? []),
            'publishers' => $names($d['publishers'] ?? []),
            'rating' => isset($d['metacritic']) ? (float)$d['metacritic'] : null,
            'age_rating' => $ageRating,
            'age_rating_logo' => $ageRatingLogo,
            'age_rating_descriptors' => [],
            'screenshots' => $shots ?: array_values(array_filter(array_map(fn($x) => $x['image'] ?? null, $best['short_screenshots'] ?? []))),
            'videos' => $videos,
            'artwork' => (string)($d['background_image'] ?? ''),
        ];
    }
}
