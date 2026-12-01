<?php
declare(strict_types=1);
require __DIR__ . '/lib/bootstrap.php';
// Manifeste d'application web (servi par PHP pour avoir le bon type MIME sur n'importe quel serveur).
$cfg = atlas_config();
header('Content-Type: application/manifest+json; charset=utf-8');
header('Cache-Control: public, max-age=3600');
echo json_encode([
    'name' => $cfg['site_name'],
    'short_name' => mb_substr($cfg['site_name'], 0, 12),
    'description' => 'Bibliothèque PlayStation hébergée sur ton NAS',
    'start_url' => './',
    'scope' => './',
    'display' => 'standalone',
    'background_color' => '#0b0e17',
    'theme_color' => '#0b0e17',
    'lang' => 'fr',
    'icons' => [
        ['src' => 'icons/icon-192.png', 'sizes' => '192x192', 'type' => 'image/png', 'purpose' => 'any'],
        ['src' => 'icons/icon-512.png', 'sizes' => '512x512', 'type' => 'image/png', 'purpose' => 'any'],
        ['src' => 'icons/maskable-512.png', 'sizes' => '512x512', 'type' => 'image/png', 'purpose' => 'maskable'],
    ],
], JSON_UNESCAPED_SLASHES | JSON_PRETTY_PRINT);
