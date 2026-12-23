<?php
declare(strict_types=1);

/**
 * IGDB (Twitch). On ne garde que les captures, les vidéos et les infos texte.
 * Les jaquettes et les fonds viennent du PKG lui-même.
 */
final class Igdb
{
    private const PLATFORM_PS4 = 48;
    private const PLATFORM_PS5 = 167;

    // age_ratings.rating (IGDB v4's deprecated-but-stable numeric enum: still the simplest
    // reliable way to name a rating and its icon file, since the replacement reference
    // endpoints (age_rating_categories/age_rating_organizations) don't document their own
    // string values). Each entry: the label shown in the app, and the slug of the icon at
    // https://www.igdb.com/icons/rating_icons/<slug>.png (confirmed against pegi/pegi_18 by
    // the owner; the others follow the same, well-known pattern but aren't individually
    // confirmed). A rating with no real public badge (GRAC's "testing" state, ACB's
    // "Refused Classification") is left out rather than guessed.
    private const AGE_RATINGS = [
        1 => ['PEGI 3', 'pegi/pegi_3'], 2 => ['PEGI 7', 'pegi/pegi_7'], 3 => ['PEGI 12', 'pegi/pegi_12'],
        4 => ['PEGI 16', 'pegi/pegi_16'], 5 => ['PEGI 18', 'pegi/pegi_18'],
        6 => ['ESRB RP', 'esrb/esrb_rp'], 7 => ['ESRB EC', 'esrb/esrb_ec'], 8 => ['ESRB E', 'esrb/esrb_e'],
        9 => ['ESRB E10+', 'esrb/esrb_e10'], 10 => ['ESRB T', 'esrb/esrb_t'], 11 => ['ESRB M', 'esrb/esrb_m'],
        12 => ['ESRB AO', 'esrb/esrb_ao'],
        13 => ['CERO A', 'cero/cero_a'], 14 => ['CERO B', 'cero/cero_b'], 15 => ['CERO C', 'cero/cero_c'],
        16 => ['CERO D', 'cero/cero_d'], 17 => ['CERO Z', 'cero/cero_z'],
        18 => ['USK 0', 'usk/usk_0'], 19 => ['USK 6', 'usk/usk_6'], 20 => ['USK 12', 'usk/usk_12'],
        21 => ['USK 16', 'usk/usk_16'], 22 => ['USK 18', 'usk/usk_18'],
        23 => ['GRAC ALL', 'grac/grac_all'], 24 => ['GRAC 12', 'grac/grac_12'], 25 => ['GRAC 15', 'grac/grac_15'],
        26 => ['GRAC 18', 'grac/grac_18'],
        28 => ['CLASS_IND L', 'class_ind/class_ind_l'], 29 => ['CLASS_IND 10', 'class_ind/class_ind_10'],
        30 => ['CLASS_IND 12', 'class_ind/class_ind_12'], 31 => ['CLASS_IND 14', 'class_ind/class_ind_14'],
        32 => ['CLASS_IND 16', 'class_ind/class_ind_16'], 33 => ['CLASS_IND 18', 'class_ind/class_ind_18'],
        34 => ['ACB G', 'acb/acb_g'], 35 => ['ACB PG', 'acb/acb_pg'], 36 => ['ACB M', 'acb/acb_m'],
        37 => ['ACB MA15+', 'acb/acb_ma15'], 38 => ['ACB R18+', 'acb/acb_r18'],
    ];
    // Preference order when a game lists several organisations' ratings: PEGI first (the
    // storefront's own region), then ESRB, then whatever else came back.
    private const AGE_RATING_PRIORITY = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12];

    public function __construct(private string $clientId, private string $secret)
    {
    }

    public function available(): bool
    {
        return $this->clientId !== '' && $this->secret !== '';
    }

    private function token(): ?string
    {
        $f = ATLAS_DATA . '/cache/igdb_token.json';
        $c = atlas_json_read($f);
        if (is_array($c) && ($c['expires'] ?? 0) > time() + 60 && ($c['client'] ?? '') === $this->clientId) {
            return $c['token'];
        }
        $url = 'https://id.twitch.tv/oauth2/token?' . http_build_query([
            'client_id' => $this->clientId,
            'client_secret' => $this->secret,
            'grant_type' => 'client_credentials',
        ]);
        [$code, $body] = Http::request('POST', $url);
        if ($code === 0) {
            throw new RuntimeException('IGDB : réseau injoignable (le serveur n\'a pas accès à Internet ?).');
        }
        $j = json_decode($body, true);
        if ($code !== 200 || empty($j['access_token'])) {
            return null;
        }
        atlas_json_write($f, [
            'token' => $j['access_token'],
            'expires' => time() + (int)($j['expires_in'] ?? 3600),
            'client' => $this->clientId,
        ]);
        return $j['access_token'];
    }

    /** @return array|null infos normalisées, ou null si rien trouvé */
    public function lookup(string $title): ?array
    {
        $tok = $this->token();
        if (!$tok) {
            throw new RuntimeException('IGDB : authentification refusée (vérifie Client ID et Client Secret).');
        }
        $variants = Http::titleVariants($title);
        $best = null;
        $bestScore = 0.0;
        foreach ($variants as $variant) {
            $term = str_replace(['"', '\\'], '', $variant);
            $q = 'search "' . $term . '"; fields name,summary,first_release_date,aggregated_rating,platforms,'
                . 'genres.name,game_modes.name,involved_companies.developer,involved_companies.publisher,'
                . 'involved_companies.company.name,cover.image_id,artworks.image_id,screenshots.image_id,videos.video_id,videos.name,'
                . 'franchises.name,keywords.name,themes.name,'
                . 'age_ratings.category,age_ratings.rating,age_ratings.rating_content_descriptions_v2.description; limit 10;';
            [$code, $body] = Http::request('POST', 'https://api.igdb.com/v4/games', [
                'Client-ID: ' . $this->clientId,
                'Authorization: Bearer ' . $tok,
                'Accept: application/json',
            ], $q);
            if ($code === 0) {
                throw new RuntimeException('IGDB : réseau injoignable.');
            }
            $list = json_decode($body, true);
            if ($code !== 200 || !is_array($list)) {
                continue;
            }
            foreach ($list as $g) {
                $s = 0.0;
                foreach ($variants as $v) {
                    $s = max($s, Http::similarity($v, (string)($g['name'] ?? '')));
                }
                $plats = $g['platforms'] ?? [];
                if (in_array(self::PLATFORM_PS5, $plats, true) || in_array(self::PLATFORM_PS4, $plats, true)) {
                    $s += 8;
                }
                if ($s > $bestScore) {
                    $bestScore = $s;
                    $best = $g;
                }
            }
            if ($bestScore >= 100) {
                break; // titre identique trouvé : inutile d'essayer les autres écritures
            }
        }
        if (!$best || $bestScore < 60) {
            return null;
        }
        return $this->normalize($best);
    }

    private function normalize(array $g): array
    {
        $dev = [];
        $pub = [];
        foreach ($g['involved_companies'] ?? [] as $ic) {
            $n = $ic['company']['name'] ?? null;
            if (!$n) {
                continue;
            }
            if (!empty($ic['developer'])) {
                $dev[] = $n;
            }
            if (!empty($ic['publisher'])) {
                $pub[] = $n;
            }
        }
        $shots = [];
        foreach ($g['screenshots'] ?? [] as $s) {
            if (!empty($s['image_id'])) {
                $shots[] = 'https://images.igdb.com/igdb/image/upload/t_1080p/' . $s['image_id'] . '.jpg';
            }
        }
        $videos = [];
        foreach ($g['videos'] ?? [] as $v) {
            if (!empty($v['video_id'])) {
                $videos[] = [
                    'site' => 'youtube',
                    'id' => $v['video_id'],
                    'name' => $v['name'] ?? 'Vidéo',
                    'url' => 'https://www.youtube.com/watch?v=' . $v['video_id'],
                ];
            }
        }
        // Age rating: the best-known one present (PEGI, then ESRB, then any other), its
        // label, its badge icon, and its content descriptors ("Blood and Gore, Intense
        // Violence…") joined into one line, in the order IGDB lists them.
        $ageRating = null;
        $ageRatingLogo = null;
        $ageDescriptors = [];
        $ageBest = null;
        foreach ($g['age_ratings'] ?? [] as $ar) {
            $rating = (int)($ar['rating'] ?? 0);
            if (!isset(self::AGE_RATINGS[$rating])) {
                continue;
            }
            $prio = array_search($rating, self::AGE_RATING_PRIORITY, true);
            $prio = $prio === false ? count(self::AGE_RATING_PRIORITY) : $prio;
            if ($ageBest === null || $prio < $ageBest['prio']) {
                $ageBest = ['rating' => $rating, 'prio' => $prio, 'descs' => array_values(array_filter(
                    array_map(fn($d) => $d['description'] ?? null, $ar['rating_content_descriptions_v2'] ?? [])
                ))];
            }
        }
        if ($ageBest !== null) {
            [$ageRating, $slug] = self::AGE_RATINGS[$ageBest['rating']];
            $ageRatingLogo = 'https://www.igdb.com/icons/rating_icons/' . $slug . '.png';
            $ageDescriptors = $ageBest['descs'];
        }
        return [
            'source' => 'igdb',
            'source_id' => $g['id'] ?? null,
            'name' => $g['name'] ?? '',
            'summary' => $g['summary'] ?? '',
            'release_date' => isset($g['first_release_date']) ? gmdate('Y-m-d', (int)$g['first_release_date']) : '',
            'genres' => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $g['genres'] ?? []))),
            'modes' => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $g['game_modes'] ?? []))),
            // Pour classer le jeu dans les Collections de la vitrine (voir atlas_collections_of) : jamais montrés tels quels.
            'franchises' => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $g['franchises'] ?? []))),
            'keywords' => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $g['keywords'] ?? []))),
            'themes' => array_values(array_filter(array_map(fn($x) => $x['name'] ?? null, $g['themes'] ?? []))),
            'developers' => array_values(array_unique($dev)),
            'publishers' => array_values(array_unique($pub)),
            'rating' => isset($g['aggregated_rating']) ? round((float)$g['aggregated_rating'], 1) : null,
            'age_rating' => $ageRating,
            'age_rating_logo' => $ageRatingLogo,
            'age_rating_descriptors' => $ageDescriptors,
            'screenshots' => $shots,
            'videos' => $videos,
            'cover' => !empty($g['cover']['image_id']) ? 'https://images.igdb.com/igdb/image/upload/t_cover_big_2x/' . $g['cover']['image_id'] . '.png' : '',
            'artwork' => !empty($g['artworks'][0]['image_id']) ? 'https://images.igdb.com/igdb/image/upload/t_1080p/' . $g['artworks'][0]['image_id'] . '.png' : '',
        ];
    }
}
