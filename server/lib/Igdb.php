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

    // Preference order when a game lists several organisations' ratings: PEGI first (the
    // storefront's own region), then ESRB, then whatever else came back (own name, as IGDB
    // gives it — see normalize()'s age-rating block).
    private const AGE_RATING_ORG_PRIORITY = ['PEGI' => 0, 'ESRB' => 1];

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
                // age_ratings.category/.rating (the old numeric enum) are deprecated by IGDB
                // in favour of these — organization/rating_category give the name directly
                // (no enum table to maintain) and rating_cover_url is IGDB's own badge image
                // (no guessed icon URL needed either).
                . 'age_ratings.organization.name,age_ratings.rating_category.rating,'
                . 'age_ratings.rating_cover_url,age_ratings.rating_content_descriptions.description; limit 10;';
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
        // Violence…") joined into one line, in the order IGDB lists them. Built from the
        // organisation's and rating's own names, and IGDB's own badge image — not a
        // hand-maintained enum table (see the query in lookup() for why).
        $ageRating = null;
        $ageRatingLogo = null;
        $ageDescriptors = [];
        $ageBest = null;
        foreach ($g['age_ratings'] ?? [] as $ar) {
            $org = trim((string)($ar['organization']['name'] ?? ''));
            $ratingName = trim((string)($ar['rating_category']['rating'] ?? ''));
            if ($org === '' || $ratingName === '') {
                continue;
            }
            $prio = self::AGE_RATING_ORG_PRIORITY[$org] ?? count(self::AGE_RATING_ORG_PRIORITY);
            if ($ageBest === null || $prio < $ageBest['prio']) {
                $logo = (string)($ar['rating_cover_url'] ?? '');
                $ageBest = [
                    'label' => $org . ' ' . $ratingName,
                    // IGDB's image URLs are protocol-relative ("//images.igdb.com/...").
                    'logo' => $logo !== '' ? (str_starts_with($logo, '//') ? 'https:' . $logo : $logo) : null,
                    'prio' => $prio,
                    'descs' => array_values(array_filter(
                        array_map(fn($d) => $d['description'] ?? null, $ar['rating_content_descriptions'] ?? [])
                    )),
                ];
            }
        }
        if ($ageBest !== null) {
            $ageRating = $ageBest['label'];
            $ageRatingLogo = $ageBest['logo'];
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
