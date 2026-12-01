<?php
declare(strict_types=1);

final class Auth
{
    public static function start(): void
    {
        if (session_status() === PHP_SESSION_NONE) {
            session_name('atlas_admin');
            session_set_cookie_params(['httponly' => true, 'samesite' => 'Lax', 'path' => '/']);
            @session_start();
        }
    }

    public static function isSetup(array $cfg): bool
    {
        return ($cfg['admin_hash'] ?? '') !== '';
    }

    public static function check(): bool
    {
        self::start();
        return !empty($_SESSION['atlas_ok']);
    }

    public static function login(array $cfg, string $password): bool
    {
        self::start();
        if (!self::isSetup($cfg) || !password_verify($password, $cfg['admin_hash'])) {
            usleep(400000);
            return false;
        }
        session_regenerate_id(true);
        $_SESSION['atlas_ok'] = true;
        return true;
    }

    public static function logout(): void
    {
        self::start();
        $_SESSION = [];
        session_destroy();
    }

    public static function csrf(): string
    {
        self::start();
        if (empty($_SESSION['csrf'])) {
            $_SESSION['csrf'] = bin2hex(random_bytes(16));
        }
        return $_SESSION['csrf'];
    }

    public static function verifyCsrf(?string $t): bool
    {
        self::start();
        return $t !== null && !empty($_SESSION['csrf']) && hash_equals($_SESSION['csrf'], $t);
    }
}
