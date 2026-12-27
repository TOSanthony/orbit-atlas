// Géode TV app - The app's own answers to the service API, so it needs no payload to browse.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/direct.hpp"

#include "orbit/json.hpp"

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <chrono>
#include <cstdio>
#include <set>
#include <string_view>
#include <thread>
#include <vector>

namespace orbit::direct
{

namespace
{

constexpr long long kIndexTtl = 300;        // seconds between two reads of the server's index
constexpr std::size_t kIndexLimit = 24u << 20;
constexpr std::size_t kPictureLimit = 12u << 20;
constexpr int kPrefetchThreads = 16;

long long now_seconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool starts_with(const std::string &s, const char *prefix)
{
    return s.rfind(prefix, 0) == 0;
}

std::string upper(std::string s)
{
    for (char &c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The title ("PPSA01605") of a game id: "PPSA01605" itself, or the part before the first '-' of an add-on's.
std::string title_of(const std::string &game_id)
{
    const std::size_t dash = game_id.find('-');
    return dash == std::string::npos ? game_id : game_id.substr(0, dash);
}

bool safe_name(const std::string &s)
{
    if (s.empty() || s.size() > 64)
        return false;
    for (const char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-')
            return false;
    return true;
}

std::string member(const std::string &key, const std::string &value)
{
    return json::quote(key) + ":" + json::quote(value);
}

bool write_file(const std::string &path, const std::string &bytes)
{
    const std::string temp = path + ".part";
    std::FILE *f = std::fopen(temp.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    std::fclose(f);
    if (!ok || std::rename(temp.c_str(), path.c_str()) != 0)
    {
        std::remove(temp.c_str());
        return false;
    }
    return true;
}

bool read_file(const std::string &path, std::string *bytes)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    bytes->clear();
    char buffer[16384];
    std::size_t n;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0)
        bytes->append(buffer, n);
    std::fclose(f);
    return true;
}

const char *extension(const char *type)
{
    const std::string t = type;
    return t == "image/png" ? "png" : t == "image/webp" ? "webp" : t == "image/jpeg" ? "jpg" : "";
}

// --- The console's own installed games, read the same way the native service's own library.c does:
// no payload needed, since this is the app's own stand-in for its API (see the file's own header). ---

// "PPSA01234" / "CUSA01234": a real, user-visible title. Other 4-letter prefixes (Sony's own
// network/system content) install the same way but are never a home-screen icon.
bool plausible_title_id(const std::string &id)
{
    if (id.size() != 9)
        return false;
    if (id.compare(0, 4, "PPSA") != 0 && id.compare(0, 4, "CUSA") != 0)
        return false;
    for (std::size_t i = 4; i < 9; ++i)
        if (!std::isdigit(static_cast<unsigned char>(id[i])))
            return false;
    return true;
}

unsigned le16(const unsigned char *p)
{
    return p[0] | static_cast<unsigned>(p[1]) << 8;
}

std::uint32_t le32(const unsigned char *p)
{
    return p[0] | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

// TITLE from a PS4 param.sfo.
bool sfo_title(const std::string &bytes, std::string *out)
{
    const auto *b = reinterpret_cast<const unsigned char *>(bytes.data());
    const std::size_t n = bytes.size();
    if (n < 20 || std::memcmp(b, "\0PSF", 4) != 0)
        return false;
    const std::size_t keys = le32(b + 8), data = le32(b + 12), count = le32(b + 16);
    if (keys > n || data > n || count > (n - 20) / 16)
        return false;
    for (std::size_t i = 0; i < count; ++i)
    {
        const unsigned char *e = b + 20 + i * 16;
        const std::size_t key = keys + le16(e), length = le32(e + 4), at = data + le32(e + 12);
        if (le16(e + 2) != 0x0204 || key >= n || std::memchr(b + key, 0, n - key) == nullptr ||
            std::strcmp(reinterpret_cast<const char *>(b + key), "TITLE") != 0 || at > n || length > n - at)
            continue;
        const char *value = reinterpret_cast<const char *>(b + at);
        out->assign(value, ::strnlen(value, length));
        return true;
    }
    return false;
}

// The default language's titleName from a PS5 param.json.
bool json_param_title(const std::string &text, std::string *out)
{
    json::Value value;
    if (!json::parse(text, &value))
        return false;
    const json::Value &names = value["localizedParameters"];
    const std::string &lang = names.text("defaultLanguage");
    const json::Value &names_for = !lang.empty() && names[lang].is_object() ? names[lang] : names["en-US"];
    *out = names_for.text("titleName");
    return !out->empty();
}

// Keeps a console-supplied name printable.
void clean_title(std::string *s)
{
    for (char &c : *s)
        if (static_cast<unsigned char>(c) < 32 || c == 127)
            c = ' ';
    while (!s->empty() && s->back() == ' ')
        s->pop_back();
    const std::size_t start = s->find_first_not_of(' ');
    if (start == std::string::npos)
        s->clear();
    else if (start > 0)
        s->erase(0, start);
}

// The game's name and platform from its param file, wherever the console keeps one (mirrors the
// native service's own read_param(), in library.c).
void read_param(const std::string &root, const std::string &id, std::string *title, std::string *platform)
{
    constexpr std::size_t kAppSuffix = 9; // "/user/app"
    const std::string drive = root.size() >= kAppSuffix ? root.substr(0, root.size() - kAppSuffix) : std::string();
    const std::string folders[4] = {
        drive + "/user/appmeta/" + id,
        "/user/appmeta/" + id,
        "/user/appmeta/external/" + id,
        root + "/" + id + "/sce_sys",
    };
    for (const std::string &folder : folders)
        for (int ps5 = 1; ps5 >= 0; --ps5)
        {
            std::string bytes;
            if (!read_file(folder + "/" + (ps5 ? "param.json" : "param.sfo"), &bytes))
                continue;
            title->clear();
            const bool found = ps5 ? json_param_title(bytes, title) : sfo_title(bytes, title);
            clean_title(title);
            if (found && !title->empty())
            {
                if (*platform == "unknown")
                    *platform = ps5 ? "ps5" : "ps4";
                return;
            }
        }
    title->clear();
}

// Where an installed copy lives, for display (mirrors the native service's own wording).
std::string install_location(const std::string &path)
{
    const bool usb = path.compare(0, 8, "/mnt/usb") == 0, ext = path.compare(0, 8, "/mnt/ext") == 0;
    if (path.compare(0, 10, "/mnt/ext1/") == 0)
        return "M.2 SSD";
    if ((usb || ext) && path.size() > 9 && std::isdigit(static_cast<unsigned char>(path[8])) && path[9] == '/')
        return (path[5] == 'u' ? std::string("USB ") : std::string("Extended storage ")) + path[8];
    if (path.compare(0, 6, "/data/") == 0 || path.compare(0, 6, "/user/") == 0)
        return "Console storage";
    return "Other location";
}

// Not every install leaves a literal app.pkg behind (see Transport::library_report()):
// Sony's own PlayGo chunk-status manifest (app.xml) is there for a game installed through
// the network package sender too, and every chunk's locus (what's local now) matching its
// req_locus (what the title needs) is Sony's own "nothing left to fetch" signal. Hand-rolled
// rather than pulled in as a dependency: the file is tiny and the attributes are plain
// decimal, no escaping to worry about.
bool playgo_fully_installed(const std::string &xml)
{
    std::size_t at = 0, chunks = 0;
    bool all_done = true;
    while (true)
    {
        const std::size_t tag = xml.find("<chunk ", at);
        if (tag == std::string::npos)
            break;
        const std::size_t end = xml.find('>', tag);
        if (end == std::string::npos)
            break;
        const std::string_view piece(xml.data() + static_cast<std::ptrdiff_t>(tag), end - tag);
        const auto attr = [&](const char *name) -> long
        {
            const std::string needle = std::string(name) + "=\"";
            const std::size_t found = piece.find(needle);
            return found == std::string_view::npos ? -1 : std::strtol(piece.data() + found + needle.size(), nullptr, 10);
        };
        const long locus = attr("locus"), req = attr("req_locus");
        ++chunks;
        if (locus < 0 || req < 0 || locus < req)
            all_done = false;
        at = end + 1;
    }
    return chunks > 0 && all_done;
}

// --- The console's own installed-content record (/system_data/priv/mms/app.db, an SQLite file),
// read without SQLite — Sony's own list, ahead of guessing from folders (see library_report()):
// one row per installed title, with its real name, its own appType (a real game is 1; the
// system's own apps and store tiles are 0, a streaming app such as Netflix or Spotify is 5),
// and its on-disk size. Ported from the native service's own appdb.c (read-only reference,
// not touched), with a few more columns pulled out of the same rows. ---
struct SqliteDb
{
    int fd = -1;
    std::uint32_t page_size = 0, usable = 0, page_count = 0, visited = 0;
    std::string error;
};

bool sqlite_fail(SqliteDb &d, const char *message)
{
    if (d.error.empty())
        d.error = message;
    return false;
}

std::uint32_t sqlite_be16(const unsigned char *p)
{
    return (static_cast<std::uint32_t>(p[0]) << 8) | p[1];
}

std::uint32_t sqlite_be32(const unsigned char *p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}

// SQLite varint, up to 9 bytes. Returns the bytes used, or 0 when it would run past `end`.
std::size_t sqlite_varint(const unsigned char *p, const unsigned char *end, std::uint64_t *value)
{
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < 9; ++i)
    {
        if (p + i >= end)
            return 0;
        if (i == 8)
        {
            *value = (v << 8) | p[i];
            return 9;
        }
        v = (v << 7) | (p[i] & 0x7f);
        if (!(p[i] & 0x80))
        {
            *value = v;
            return i + 1;
        }
    }
    return 0;
}

bool sqlite_read_page(SqliteDb &d, std::uint32_t number, unsigned char *buffer)
{
    if (number == 0 || number > d.page_count)
        return sqlite_fail(d, "page number outside the file");
    if (++d.visited > 4000000u)
        return sqlite_fail(d, "too many pages");
    const off_t offset = static_cast<off_t>(number - 1) * static_cast<off_t>(d.page_size);
    std::size_t done = 0;
    while (done < d.page_size)
    {
        const ssize_t n = pread(d.fd, buffer + done, d.page_size - done, offset + static_cast<off_t>(done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return sqlite_fail(d, "short read");
        done += static_cast<std::size_t>(n);
    }
    return true;
}

// The full payload of a table leaf cell (overflow pages followed); false when the row is too
// large to be an app entry (skipped, not an error) or on a real error (d.error set).
bool sqlite_cell_payload(SqliteDb &d, const unsigned char *cell, const unsigned char *limit,
                         std::vector<unsigned char> *out, std::uint64_t *size_out)
{
    std::uint64_t size, key;
    const std::size_t a = sqlite_varint(cell, limit, &size);
    if (!a)
        return sqlite_fail(d, "cell out of page");
    const std::size_t b = sqlite_varint(cell + a, limit, &key);
    if (!b)
        return sqlite_fail(d, "cell out of page");
    const unsigned char *body = cell + a + b;
    if (size > 256u * 1024u)
        return false; // not an app entry: skipped, no error
    const std::uint32_t u = d.usable, x = u - 35;
    std::uint32_t local = static_cast<std::uint32_t>(size);
    bool overflow = false;
    if (size > x)
    {
        const std::uint32_t m = ((u - 12) * 32 / 255) - 23;
        const std::uint32_t k = m + static_cast<std::uint32_t>((size - m) % (u - 4));
        local = k <= x ? k : m;
        overflow = true;
    }
    if (body + local + (overflow ? 4 : 0) > limit)
        return sqlite_fail(d, "cell out of page");
    out->assign(static_cast<std::size_t>(size) + 1, 0);
    std::memcpy(out->data(), body, local);
    if (overflow)
    {
        std::uint32_t next = sqlite_be32(body + local);
        std::uint64_t have = local;
        std::vector<unsigned char> page(d.page_size);
        std::uint32_t hops = 0, limit_hops = static_cast<std::uint32_t>((256u * 1024u) / (u - 4)) + 2;
        while (have < size)
        {
            if (!next || ++hops > limit_hops || !sqlite_read_page(d, next, page.data()))
                return sqlite_fail(d, "bad overflow chain");
            const std::uint64_t take = size - have < u - 4 ? size - have : u - 4;
            std::memcpy(out->data() + have, page.data() + 4, static_cast<std::size_t>(take));
            have += take;
            next = sqlite_be32(page.data());
        }
    }
    *size_out = size;
    return true;
}

enum class SqliteKind
{
    null_,
    int_,
    text_,
    other_,
};

struct SqliteColumn
{
    SqliteKind kind = SqliteKind::null_;
    std::int64_t integer = 0;
    const unsigned char *text = nullptr;
    std::size_t length = 0;
};

// Splits a record into columns.
bool sqlite_decode(const unsigned char *payload, std::uint64_t size, std::vector<SqliteColumn> *cols)
{
    static const unsigned char widths[10] = {0, 1, 2, 3, 4, 6, 8, 8, 0, 0};
    const unsigned char *end = payload + size;
    std::uint64_t header;
    const std::size_t n = sqlite_varint(payload, end, &header);
    if (!n || header > size || header < n)
        return false;
    const unsigned char *types = payload + n, *types_end = payload + header, *data = payload + header;
    cols->clear();
    while (types < types_end)
    {
        std::uint64_t t;
        const std::size_t used = sqlite_varint(types, types_end, &t);
        if (!used || cols->size() >= 256 || t == 10 || t == 11)
            return false;
        types += used;
        SqliteColumn col;
        std::uint64_t length;
        if (t >= 12)
        {
            length = (t - 12) / 2;
            if (length > static_cast<std::uint64_t>(end - data))
                return false;
            if (t & 1)
            {
                col.kind = SqliteKind::text_;
                col.text = data;
                col.length = static_cast<std::size_t>(length);
            }
        }
        else
        {
            length = widths[t];
            if (length > static_cast<std::uint64_t>(end - data))
                return false;
            if (t == 0)
                col.kind = SqliteKind::null_;
            else if (t == 8 || t == 9)
            {
                col.kind = SqliteKind::int_;
                col.integer = static_cast<std::int64_t>(t) - 8;
            }
            else if (t >= 1 && t <= 6)
            {
                std::int64_t v = static_cast<std::int8_t>(data[0]);
                for (std::uint64_t i = 1; i < length; ++i)
                    v = static_cast<std::int64_t>((static_cast<std::uint64_t>(v) << 8) | data[i]);
                col.kind = SqliteKind::int_;
                col.integer = v;
            }
        }
        cols->push_back(col);
        data += length;
    }
    return true;
}

// In-order walk of a table b-tree, calling `visit` for every row (every leaf cell).
bool sqlite_walk(SqliteDb &d, std::uint32_t root, int depth, const std::function<void(const std::vector<SqliteColumn> &)> &visit)
{
    if (depth > 24)
        return sqlite_fail(d, "b-tree too deep");
    std::vector<unsigned char> page(d.page_size);
    if (!sqlite_read_page(d, root, page.data()))
        return false;
    const std::size_t at0 = root == 1 ? 100 : 0;
    const unsigned type = page[at0];
    const std::uint32_t cells = sqlite_be16(page.data() + at0 + 3);
    const std::size_t header_size = type == 0x05 ? 12 : 8;
    if (type != 0x0d && type != 0x05)
        return sqlite_fail(d, "not a table page");
    if (at0 + header_size + static_cast<std::size_t>(cells) * 2 > d.usable)
        return sqlite_fail(d, "bad cell count");
    for (std::uint32_t i = 0; i < cells; ++i)
    {
        const std::uint32_t at = sqlite_be16(page.data() + at0 + header_size + static_cast<std::size_t>(i) * 2);
        if (at < at0 + header_size + static_cast<std::size_t>(cells) * 2 || at >= d.usable)
            return sqlite_fail(d, "bad cell pointer");
        const unsigned char *cell = page.data() + at, *limit = page.data() + d.usable;
        if (type == 0x05)
        {
            if (cell + 4 > limit)
                return sqlite_fail(d, "cell out of page");
            if (!sqlite_walk(d, sqlite_be32(cell), depth + 1, visit))
                return false;
        }
        else
        {
            std::vector<unsigned char> payload;
            std::uint64_t size = 0;
            if (!sqlite_cell_payload(d, cell, limit, &payload, &size))
            {
                if (!d.error.empty())
                    return false;
                continue;
            }
            std::vector<SqliteColumn> cols;
            if (sqlite_decode(payload.data(), size, &cols))
                visit(cols);
        }
    }
    if (type == 0x05)
        return sqlite_walk(d, sqlite_be32(page.data() + at0 + 8), depth + 1, visit);
    return true;
}

struct SqliteTable
{
    std::uint32_t root = 0;
    std::string sql;
    bool found = false;
};

// sqlite_master: the table's root page and its CREATE TABLE statement (for column_index below).
bool sqlite_find_table(SqliteDb &d, const std::string &table, SqliteTable *info)
{
    return sqlite_walk(d, 1, 0,
                        [&](const std::vector<SqliteColumn> &cols)
                        {
                            if (info->found || cols.size() < 5)
                                return;
                            if (cols[0].kind != SqliteKind::text_ || cols[1].kind != SqliteKind::text_ ||
                                cols[3].kind != SqliteKind::int_ || cols[4].kind != SqliteKind::text_)
                                return;
                            if (cols[0].length != 5 || std::memcmp(cols[0].text, "table", 5) != 0)
                                return;
                            if (cols[1].length != table.size() || std::memcmp(cols[1].text, table.data(), table.size()) != 0)
                                return;
                            if (cols[3].integer <= 0 || cols[3].integer > 0x7fffffff)
                                return;
                            info->root = static_cast<std::uint32_t>(cols[3].integer);
                            info->sql.assign(reinterpret_cast<const char *>(cols[4].text), cols[4].length);
                            info->found = true;
                        });
}

// Index of a column in a CREATE TABLE statement, or -1. Skips constraint clauses.
int sqlite_column_index(const std::string &sql, const char *name)
{
    const char *p = std::strchr(sql.c_str(), '(');
    if (!p)
        return -1;
    ++p;
    const std::size_t want = std::strlen(name);
    int index = 0;
    while (*p)
    {
        while (std::isspace(static_cast<unsigned char>(*p)))
            ++p;
        const char *start = p;
        const char quote = (*p == '"' || *p == '`' || *p == '\'') ? *p : *p == '[' ? ']' : 0;
        if (quote)
            start = ++p;
        const char *stop = start;
        if (quote)
        {
            while (*stop && *stop != quote)
                ++stop;
        }
        else
        {
            while (*stop && !std::isspace(static_cast<unsigned char>(*stop)) && *stop != ',' && *stop != ')')
                ++stop;
        }
        const std::size_t n = static_cast<std::size_t>(stop - start);
        static const char *const keywords[] = {"PRIMARY", "UNIQUE", "CHECK", "FOREIGN", "CONSTRAINT"};
        bool constraint = false;
        for (const char *kw : keywords)
            if (!quote && n == std::strlen(kw) && strncasecmp(start, kw, n) == 0)
                constraint = true;
        if (!constraint)
        {
            if (n == want && strncasecmp(start, name, n) == 0)
                return index;
            ++index;
        }
        int depth = 0;
        for (p = stop; *p; ++p)
        {
            if (*p == '(')
                ++depth;
            else if (*p == ')')
            {
                if (depth == 0)
                    return -1;
                --depth;
            }
            else if (*p == ',' && depth == 0)
            {
                ++p;
                break;
            }
            else if (*p == '\'' || *p == '"')
            {
                const char q = *p;
                for (++p; *p && *p != q; ++p)
                {
                }
                if (!*p)
                    return -1;
            }
        }
    }
    return -1;
}

struct AppDbRow
{
    std::string title_id, title_name;
    long long app_type = -1;
    long long size = 0;
};

// tbl_contentinfo, straight from Sony's own /system_data/priv/mms/app.db: every installed
// title, a real game or not. appType tells them apart (1: a real game; 0: the system's own
// tiles and store icons; 5: a streaming app such as Netflix, Prime Video or Spotify).
bool read_app_db(const std::string &path, std::vector<AppDbRow> *out, std::string *error)
{
    SqliteDb d;
    d.fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (d.fd < 0)
    {
        if (error)
            *error = "cannot open the file (errno " + std::to_string(errno) + ")";
        return false;
    }
    const auto done = [&](bool ok) -> bool
    {
        if (!ok && error)
            *error = d.error.empty() ? "read failed" : d.error;
        close(d.fd);
        return ok;
    };
    unsigned char header[100];
    const ssize_t n = pread(d.fd, header, sizeof header, 0);
    if (n != static_cast<ssize_t>(sizeof header) || std::memcmp(header, "SQLite format 3", 16) != 0)
        return done(sqlite_fail(d, "not an SQLite file"));
    d.page_size = sqlite_be16(header + 16);
    if (d.page_size == 1)
        d.page_size = 65536;
    if (d.page_size < 512 || (d.page_size & (d.page_size - 1)) != 0)
        return done(sqlite_fail(d, "bad page size"));
    d.usable = d.page_size - header[20];
    if (d.usable < 480)
        return done(sqlite_fail(d, "bad reserved space"));
    if (sqlite_be32(header + 56) != 1)
        return done(sqlite_fail(d, "unsupported text encoding"));
    const off_t size = lseek(d.fd, 0, SEEK_END);
    if (size < static_cast<off_t>(d.page_size))
        return done(sqlite_fail(d, "file too small"));
    d.page_count = static_cast<std::uint32_t>(size / d.page_size);
    SqliteTable table;
    if (!sqlite_find_table(d, "tbl_contentinfo", &table))
        return done(false);
    if (!table.found)
        return done(sqlite_fail(d, "tbl_contentinfo not found"));
    const int id_col = sqlite_column_index(table.sql, "titleId");
    const int name_col = sqlite_column_index(table.sql, "titleName");
    const int type_col = sqlite_column_index(table.sql, "appType");
    const int size_col = sqlite_column_index(table.sql, "size");
    if (id_col < 0)
        return done(sqlite_fail(d, "unexpected table layout"));
    const bool ok = sqlite_walk(d, table.root, 0,
                                [&](const std::vector<SqliteColumn> &cols)
                                {
                                    if (static_cast<std::size_t>(id_col) >= cols.size())
                                        return;
                                    const SqliteColumn &id = cols[static_cast<std::size_t>(id_col)];
                                    if (id.kind != SqliteKind::text_ || id.length != 9)
                                        return;
                                    AppDbRow row;
                                    row.title_id.assign(reinterpret_cast<const char *>(id.text), 9);
                                    if (!plausible_title_id(row.title_id))
                                        return;
                                    if (name_col >= 0 && static_cast<std::size_t>(name_col) < cols.size() &&
                                        cols[static_cast<std::size_t>(name_col)].kind == SqliteKind::text_)
                                    {
                                        const SqliteColumn &nm = cols[static_cast<std::size_t>(name_col)];
                                        row.title_name.assign(reinterpret_cast<const char *>(nm.text), nm.length);
                                    }
                                    if (type_col >= 0 && static_cast<std::size_t>(type_col) < cols.size() &&
                                        cols[static_cast<std::size_t>(type_col)].kind == SqliteKind::int_)
                                        row.app_type = cols[static_cast<std::size_t>(type_col)].integer;
                                    if (size_col >= 0 && static_cast<std::size_t>(size_col) < cols.size() &&
                                        cols[static_cast<std::size_t>(size_col)].kind == SqliteKind::int_)
                                        row.size = cols[static_cast<std::size_t>(size_col)].integer;
                                    out->push_back(std::move(row));
                                });
    return done(ok);
}

} // namespace

std::string Transport::resolve(const std::string &base, const std::string &reference)
{
    if (reference.find("://") != std::string::npos)
        return reference;
    const std::size_t scheme = base.find("://");
    if (scheme == std::string::npos || reference.empty())
        return {};
    const std::size_t host_end = base.find('/', scheme + 3);
    const std::string origin = host_end == std::string::npos ? base : base.substr(0, host_end);
    if (reference[0] == '/')
        return origin + reference;
    std::string path = host_end == std::string::npos ? "/" : base.substr(host_end);
    const std::size_t cut = path.find_first_of("?#");
    if (cut != std::string::npos)
        path.resize(cut);
    path.resize(path.rfind('/') + 1);
    return origin + path + reference;
}

const char *Transport::picture_type(const std::string &b)
{
    if (b.size() > 8 && b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0)
        return "image/png";
    if (b.size() > 3 && static_cast<unsigned char>(b[0]) == 0xFF && static_cast<unsigned char>(b[1]) == 0xD8)
        return "image/jpeg";
    if (b.size() > 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0)
        return "image/webp";
    return "";
}

Transport::Transport(http::Transport &service, starter::Starter *starter, std::string dir, Fetch fetch,
                     starter::Starter *updater_starter)
    : service_(service), starter_(starter), updater_starter_(updater_starter), dir_(std::move(dir)), fetch_(std::move(fetch))
{
    ::mkdir(dir_.c_str(), 0777);
    ::mkdir((dir_ + "/art").c_str(), 0777);
    load_state();
}

Transport::~Transport()
{
    stopping_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_next_ = queue_.size();
    }
    std::vector<std::thread> threads;
    {
        std::lock_guard<std::mutex> lock(threads_mutex_);
        threads.swap(threads_);
    }
    for (std::thread &t : threads)
        if (t.joinable())
            t.join();
}

void Transport::set_log(std::function<void(const std::string &)> log)
{
    log_ = std::move(log);
}

void Transport::log(const std::string &line) const
{
    if (log_)
        log_("direct: " + line);
}

http::Response Transport::text(int status, std::string body) const
{
    http::Response r;
    r.status = status;
    r.body = std::move(body);
    r.content_type = "application/json";
    return r;
}

// --- Local state: the server address and the favourites -------------------------------------------------

void Transport::load_state()
{
    std::string bytes;
    if (read_file(dir_ + "/geode.json", &bytes))
    {
        json::Value v;
        if (json::parse(bytes, &v) && v.is_object())
        {
            nas_url_ = v.text("nas");
            for (const json::Value &f : v["favorites"].items())
                if (f.is_string())
                    favourites_.push_back(f.as_string());
        }
    }
    // A file you can drop over FTP before the first launch: one line, the address of the server's index.
    if (nas_url_.empty() && read_file(dir_ + "/nas-url.txt", &bytes))
    {
        while (!bytes.empty() && std::isspace(static_cast<unsigned char>(bytes.back())))
            bytes.pop_back();
        nas_url_ = bytes.substr(0, bytes.find('\n'));
    }
    // Géode's own NAS, fixed in the code: nothing in Settings asks for this address or
    // looks for it on the network any more, so a console with no geode.json yet (or an
    // old one from before this was hardcoded, saved with no address) must not sit on an
    // empty nas_url_ waiting for input that can no longer come.
    if (nas_url_.empty())
        nas_url_ = "https://jellyfinarr.synology.me/orbit-atlas/api.php?r=nas";
}

void Transport::save_state()
{
    std::string out = "{" + member("nas", nas_url_) + ",\"favorites\":[";
    for (std::size_t i = 0; i < favourites_.size(); ++i)
        out += (i ? "," : "") + json::quote(favourites_[i]);
    out += "]}";
    write_file(dir_ + "/geode.json", out);
}

// --- The server's index -----------------------------------------------------------------------------------

bool Transport::refresh_index(const std::string *saved)
{
    std::string url;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        url = nas_url_;
    }
    if (url.empty())
        return false;
    http::Response r;
    if (saved != nullptr)
    {
        r.status = 200; // the copy kept on the console from the last read
        r.body = *saved;
    }
    else
        r = fetch_(url, 40, kIndexLimit, std::string());
    std::lock_guard<std::mutex> lock(mutex_);
    if (saved == nullptr)
        indexed_at_ = now_seconds();
    if (!r.error.empty() || r.status < 200 || r.status >= 300)
    {
        nas_error_ = r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error;
        return false;
    }
    json::Value doc;
    if (!json::parse(r.body, &doc) || !doc["releases"].is_array())
    {
        nas_error_ = "The server's index is not in the expected format.";
        return false;
    }
    nas_error_.clear();
    const std::string digest = std::to_string(r.body.size()) + ":" + std::to_string(std::hash<std::string>{}(r.body));
    if (loaded_ && digest == index_digest_)
        return true;
    index_digest_ = digest;
    if (saved == nullptr)
        write_file(dir_ + "/index-cache.json", r.body);

    std::vector<Entry> entries;
    std::set<std::string> ids;
    std::map<std::string, std::string> platform_of, title_of_game;
    for (const json::Value &row : doc["releases"].items())
    {
        Entry e;
        e.id = row.text("id");
        e.title_id = upper(row.text("titleId"));
        e.game_id = upper(row.text("gameId"));
        if (e.game_id.empty() && e.title_id.size() == 9)
            e.game_id = e.title_id;
        e.platform = row.text("platform").empty() ? "ps5" : row.text("platform");
        e.title = row.text("title");
        e.url = resolve(url, row.text("url"));
        e.filename = row.text("filename");
        e.size = row.number("sizeBytes");
        if (e.id.empty() || e.game_id.empty() || !ids.insert(e.id).second)
            continue;
        // One game cannot span platforms.
        auto seen = platform_of.find(e.game_id);
        if (seen != platform_of.end() && seen->second != e.platform)
            continue;
        platform_of[e.game_id] = e.platform;
        e.addon = row.text("tagline") == "DLC" && e.title_id.size() == 9;
        if (!e.addon && !title_of_game.count(e.game_id))
            title_of_game[e.game_id] = e.title;

        const std::string cover = row.text("cover"), hero = row.text("hero");
        e.cover = cover.empty() ? std::string() : resolve(url, cover);
        e.hero = hero.empty() ? std::string() : resolve(url, hero);
        const std::string age_rating_logo = row.text("ageRatingLogo");
        e.age_rating_logo = age_rating_logo.empty() ? std::string() : resolve(url, age_rating_logo);
        for (const json::Value &s : row["screenshots"].items())
            if (s.is_string() && e.shots.size() < 24)
                e.shots.push_back(resolve(url, s.as_string()));
        for (const json::Value &s : row["videoThumbs"].items())
            if (e.thumbs.size() < 24)
                e.thumbs.push_back(s.is_string() ? resolve(url, s.as_string()) : std::string());

        // The view: what the service would list for it.
        std::string v = "{";
        auto add = [&](const std::string &key, const std::string &value) { v += member(key, value) + ","; };
        const std::string id_for_view = e.addon ? e.game_id + "-" + e.id : e.id;
        add("id", e.id); // the service finds the file by this id; only the game id of an add-on is composed
        add("title", e.title);
        add("titleId", e.title_id);
        add("gameId", e.addon ? id_for_view : e.game_id);
        add("filename", row.text("filename"));
        add("platform", e.platform);
        add("sha256", row.text("sha256"));
        add("sourceId", "nas");
        add("provider", "nas");
        add("format", row.text("format").empty() ? "FPKG" : row.text("format"));
        for (const char *key : {"genre", "tagline", "description", "publisher", "releaseDate", "version", "addedAt",
                                "region", "genres", "modes", "developers", "publishers", "rating", "notes",
                                "sourceCheckedAt", "collections", "ageRating", "ageRatingDescriptors"})
            add(key, row.text(key));
        // The badge itself (ageRatingLogo) isn't in this view: like cover/hero, it's fetched
        // separately through /api/v1/art/<id>/ageRatingLogo (e.age_rating_logo, above), not
        // carried as a URL in the catalogue item.
        if (e.addon)
        {
            add("addonId", id_for_view);
            add("baseGameId", e.game_id);
            add("baseGameTitle", "@@base@@"); // filled in below, when every game is known
            add("addonType", "content-pack");
            if (!row.text("contentId").empty())
                add("contentId", row.text("contentId"));
            v += "\"requirements\":{\"titleIds\":[" + json::quote(e.title_id) +
                 "],\"edition\":\"\",\"minimumVersion\":\"\",\"notes\":\"\"},";
        }
        auto list = [&](const char *key, const char *from) {
            const json::Value &a = row[from];
            if (!a.is_array())
                return;
            v += json::quote(key) + ":[";
            bool first = true;
            for (const json::Value &s : a.items())
            {
                if (!first)
                    v += ",";
                first = false;
                v += json::quote(s.is_string() ? (std::string(from) == "screenshots" || std::string(from) == "videoStreams"
                                                      ? resolve(url, s.as_string())
                                                      : s.as_string())
                                               : std::string());
            }
            v += "],";
        };
        list("screenshots", "screenshots");
        list("videos", "videos");
        list("videoIds", "videoIds");
        list("videoStreams", "videoStreams");
        v += "\"artworkLayout\":" + json::quote(e.hero.empty() ? "ambient" : "wide") + ",";
        v += "\"consoleVerified\":false,\"browserAvailable\":false,\"directAvailable\":true,";
        v += "\"sizeBytes\":" + std::to_string(static_cast<long long>(row.number("sizeBytes"))) + "}";
        e.view = std::move(v);
        entries.push_back(std::move(e));
    }
    // An add-on names its game; the one the index lists, else its own title.
    for (Entry &e : entries)
    {
        const std::size_t mark = e.view.find("\"@@base@@\"");
        if (mark == std::string::npos)
            continue;
        const auto base = title_of_game.find(e.game_id);
        e.view.replace(mark, 10, json::quote(base != title_of_game.end() ? base->second : e.title));
    }

    entries_ = std::move(entries);
    by_game_.clear();
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        const std::string &g = entries_[i].game_id;
        auto it = by_game_.find(g);
        if (it == by_game_.end() || (entries_[it->second].addon && !entries_[i].addon))
            by_game_[g] = i;
    }
    ++revision_;
    loaded_ = true;
    log("index read: " + std::to_string(entries_.size()) + " rows");
    return true;
}

// The first answer about the system waits for the index and starts the picture pass, so the splash
// screen has something to wait for instead of an empty catalogue.
void Transport::ensure_loaded()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (first_try_ || nas_url_.empty())
            return;
        first_try_ = true;
    }
    if (refreshing_.exchange(true))
        return;
    // The copy of the last read is enough to start: the catalogue shows at once and the server is read again
    // in the background (a slow or sleeping server no longer holds the start screen).
    std::string saved;
    if (read_file(dir_ + "/index-cache.json", &saved) && refresh_index(&saved))
    {
        start_prefetch();
        refreshing_ = false;
        std::lock_guard<std::mutex> lock(threads_mutex_);
        if (!stopping_)
            threads_.emplace_back(
                [this]
                {
                    if (!refreshing_.exchange(true))
                    {
                        if (refresh_index() && !stopping_)
                            start_prefetch();
                        refreshing_ = false;
                    }
                });
        return;
    }
    if (refresh_index())
        start_prefetch();
    refreshing_ = false;
}

void Transport::refresh_index_if_stale()
{
    long long age;
    bool have;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        have = !nas_url_.empty();
        age = now_seconds() - indexed_at_;
        if (!loaded_ && indexed_at_ == 0)
            age = kIndexTtl + 1;
    }
    if (!have || age <= kIndexTtl || refreshing_.exchange(true))
        return;
    std::lock_guard<std::mutex> lock(threads_mutex_);
    if (stopping_)
        return;
    threads_.emplace_back(
        [this]
        {
            if (refresh_index() && !stopping_)
                start_prefetch();
            refreshing_ = false;
        });
}

// --- Pictures -------------------------------------------------------------------------------------------

std::string Transport::art_path(const std::string &title, const char *kind, const char *type) const
{
    return dir_ + "/art/" + title + "_" + kind + "." + extension(type);
}

bool Transport::read_cached(const std::string &title, const char *kind, std::string *bytes, std::string *type) const
{
    for (const char *t : {"image/png", "image/jpeg", "image/webp"})
    {
        if (read_file(art_path(title, kind, t), bytes) && picture_type(*bytes)[0])
        {
            *type = picture_type(*bytes);
            return true;
        }
    }
    return false;
}

bool Transport::download_picture(const std::string &title, const char *kind, const std::string &url,
                                 std::string *bytes, std::string *type)
{
    if (url.empty() || !safe_name(title))
        return false;
    const http::Response r = fetch_(url, 40, kPictureLimit, std::string());
    if (!r.error.empty() || r.status != 200)
        return false;
    const char *t = picture_type(r.body);
    if (!t[0])
        return false; // an error page, not a picture
    write_file(art_path(title, kind, t), r.body);
    *bytes = r.body;
    *type = t;
    return true;
}

// Covers and backgrounds of every title, 16 at a time, before the app shows anything.
void Transport::start_prefetch()
{
    std::vector<std::pair<std::string, const char *>> jobs;
    std::vector<std::string> urls;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> seen;
        for (const Entry &e : entries_)
        {
            if (e.addon || !safe_name(e.game_id) || !seen.insert(e.game_id).second)
                continue;
            // Only what is not on the console yet: the progress counts the pictures still to come.
            std::string bytes, type;
            if (!e.cover.empty() && !read_cached(e.game_id, "cover", &bytes, &type))
            {
                jobs.emplace_back(e.game_id, "cover");
                urls.push_back(e.cover);
            }
            if (!e.hero.empty() && !read_cached(e.game_id, "hero", &bytes, &type))
            {
                jobs.emplace_back(e.game_id, "hero");
                urls.push_back(e.hero);
            }
            if (!e.age_rating_logo.empty() && !read_cached(e.game_id, "agerating", &bytes, &type))
            {
                jobs.emplace_back(e.game_id, "agerating");
                urls.push_back(e.age_rating_logo);
            }
        }
        queue_ = std::move(jobs);
        queue_urls_ = std::move(urls);
        queue_next_ = 0;
        art_total_ = static_cast<int>(queue_.size());
        art_done_ = 0;
        art_ready_ = queue_.empty();
        art_reported_ = true;
    }
    int expected = 0;
    std::lock_guard<std::mutex> lock(threads_mutex_);
    if (!stopping_ && art_workers_.compare_exchange_strong(expected, kPrefetchThreads))
        for (int i = 0; i < kPrefetchThreads; ++i)
            threads_.emplace_back([this] { prefetch_worker(); });
}

void Transport::prefetch_worker()
{
    for (;;)
    {
        std::string title, url;
        const char *kind = "";
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (queue_next_ >= queue_.size())
                break;
            title = queue_[queue_next_].first;
            kind = queue_[queue_next_].second;
            url = queue_urls_[queue_next_];
            ++queue_next_;
        }
        std::string bytes, type;
        if (!read_cached(title, kind, &bytes, &type))
            download_picture(title, kind, url, &bytes, &type);
        if (++art_done_ >= art_total_)
            art_ready_ = true;
    }
    if (--art_workers_ == 0)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A pass that finished (or found nothing left) never keeps the splash waiting.
        art_ready_ = true;
        if (queue_next_ >= queue_.size())
            queue_next_ = queue_.size();
    }
}

const Transport::Entry *Transport::find_locked(const std::string &game_id) const
{
    auto it = by_game_.find(game_id);
    if (it == by_game_.end())
        it = by_game_.find(title_of(game_id));
    return it == by_game_.end() ? nullptr : &entries_[it->second];
}

http::Response Transport::art(const std::string &game_id, const std::string &kind)
{
    const std::string title = title_of(game_id);
    std::string url, which;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const Entry *e = find_locked(game_id);
        if (!e)
            return text(404, "{\"error\":\"Unknown game.\"}");
        if (kind == "cover")
            url = e->cover, which = "cover";
        else if (kind == "hero")
            url = e->hero, which = "hero";
        else if (kind == "ageRatingLogo")
            url = e->age_rating_logo, which = "agerating";
        else if (starts_with(kind, "shot"))
        {
            const int n = std::atoi(kind.c_str() + 4);
            if (n >= 1 && n <= 24 && static_cast<std::size_t>(n) <= e->shots.size())
                url = e->shots[static_cast<std::size_t>(n - 1)];
            else if (n > 24 && n <= 48 && static_cast<std::size_t>(n - 25) < e->thumbs.size())
                url = e->thumbs[static_cast<std::size_t>(n - 25)];
        }
    }
    std::string bytes, type;
    if (!which.empty() && read_cached(title, which.c_str(), &bytes, &type))
    {
    }
    else if (url.empty())
        return text(404, "{\"error\":\"No picture.\"}");
    else if (!which.empty())
    {
        // Not on the disk yet and not reachable right now (the pass is busy): the app asks again shortly.
        if (!download_picture(title, which.c_str(), url, &bytes, &type))
            return text(202, "{}");
    }
    else
    {
        // Screenshots and trailer thumbnails stay on the internet: fetched live, never saved.
        const http::Response r = fetch_(url, 30, kPictureLimit, std::string());
        const char *t = picture_type(r.body);
        if (!r.error.empty() || r.status != 200 || !t[0])
            return text(404, "{\"error\":\"The picture could not be fetched.\"}");
        bytes = r.body;
        type = t;
    }
    http::Response out;
    out.status = 200;
    out.body = std::move(bytes);
    out.content_type = type;
    return out;
}

// --- What the app asks the service ----------------------------------------------------------------------

http::Response Transport::system_report()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ps4_loaded_)
    {
        // The choice to hide PS4 games, kept next to the other saved settings.
        std::string saved;
        ps4_hidden_ = read_file(dir_ + "/ps4-hidden.txt", &saved) && saved.compare(0, 1, "1") == 0;
        std::string sounds;
        if (read_file(dir_ + "/sounds.txt", &sounds) && sounds.size() >= 3)
        {
            sounds_off_ = sounds[0] == '1';
            sound_volume_ = std::max(0, std::min(100, std::atoi(sounds.c_str() + 2)));
        }
        ps4_loaded_ = true;
    }
    std::string out = "{" + member("name", "Géode") + "," + member("version", "") + "," + member("platform", "ps5");
    out += ",\"apis\":{\"gameUpdates\":0,\"artwork\":2}";
    out += ",\"paired\":false,\"localSessionAvailable\":true,\"stateHealthy\":true";
    out += ",\"catalogueRevision\":" + std::to_string(revision_);
    out += "," + member("instanceId", "direct");
    out += ",\"stopping\":false";
    out += std::string(",\"ps4Hidden\":") + (ps4_hidden_ ? "true" : "false");
    out += std::string(",\"soundsOff\":") + (sounds_off_ ? "true" : "false") + ",\"soundVolume\":" + std::to_string(sound_volume_);
    if (art_reported_)
        out += std::string(",\"artPrefetch\":{\"ready\":") + (art_ready_ ? "true" : "false") +
               ",\"total\":" + std::to_string(art_total_) + ",\"done\":" + std::to_string(art_done_.load()) + "}";
    out += "}";
    return text(200, out);
}

http::Response Transport::sources_report()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const Entry &e : entries_)
        count += e.addon ? 0 : 1;
    std::string host = nas_url_;
    const std::size_t scheme = host.find("://");
    if (scheme != std::string::npos)
        host = host.substr(scheme + 3);
    host = host.substr(0, host.find('/'));
    std::string out = "{\"enabled\":[\"nas\"],\"acknowledged\":true,\"noticeVersion\":1";
    out += std::string(",\"nasConfigured\":") + (nas_url_.empty() ? "false" : "true");
    out += "," + member("nasHost", host) + ",\"nasCount\":" + std::to_string(count);
    out += "," + member("nasError", nas_error_);
    out += ",\"options\":[{\"id\":\"nas\",\"label\":\"My NAS\",\"releaseCount\":" + std::to_string(count) +
           ",\"downloadReady\":true}]}";
    return text(200, out);
}

http::Response Transport::save_sources(const http::Request &request)
{
    json::Value body;
    if (json::parse(request.body, &body) && body.has("nasUrl"))
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            nas_url_ = body.text("nasUrl");
            while (!nas_url_.empty() && std::isspace(static_cast<unsigned char>(nas_url_.back())))
                nas_url_.pop_back();
            indexed_at_ = 0;
            loaded_ = false;
            index_digest_.clear();
            entries_.clear();
            by_game_.clear();
            ++revision_;
            save_state();
        }
        if (refresh_index())
            start_prefetch();
    }
    return sources_report();
}

http::Response Transport::catalogue(bool addons)
{
    refresh_index_if_stale();
    std::lock_guard<std::mutex> lock(mutex_);
    std::string out = "[";
    bool first = true;
    for (const Entry &e : entries_)
    {
        if (e.addon != addons)
            continue;
        out += (first ? "" : ",") + e.view;
        first = false;
    }
    return text(200, out + "]");
}

http::Response Transport::favourites(const http::Request &request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (request.method == "POST")
    {
        json::Value body;
        if (json::parse(request.body, &body))
        {
            const std::string id = body.text("gameId");
            favourites_.erase(std::remove(favourites_.begin(), favourites_.end(), id), favourites_.end());
            if (!id.empty() && body.flag("favorite"))
                favourites_.push_back(id);
            save_state();
        }
    }
    std::string out = "[";
    for (std::size_t i = 0; i < favourites_.size(); ++i)
        out += (i ? "," : "") + json::quote(favourites_[i]);
    return text(200, out + "]");
}

// Everything the service used to answer, now the console's business: it keeps its own downloads list and
// drives. A download goes to the one-shot installer.
// One place, the console: its installer chooses where a game goes and always has room. (Reading the real free
// space with statvfs is the suspect of a crash on the console in build 176, so none is given.)
std::string Transport::storage_json() const
{
    return "[{\"id\":\"console\",\"label\":\"Console\",\"path\":\"/\",\"freeBytes\":1e12,"
           "\"totalBytes\":1e12,\"pendingBytes\":0,\"projectedFreeBytes\":1e12,\"external\":false}]";
}

// The games actually installed on this console. Tried in order:
// 1. Sony's own record (/system_data/priv/mms/app.db, tbl_contentinfo) — the system's own
//    answer, with a real title name and appType to separate a game from a store tile or a
//    streaming app; nothing to guess at.
// 2. A folder scan (the native service's own library.c does the same thing): a game's own
//    folder, under /user/app or a drive's, holding either an app.pkg (most jailbreaks) or,
//    failing that, a PlayGo manifest (app.xml) showing every chunk fully fetched (this
//    console's own remote installer leaves no app.pkg at all — see playgo_fully_installed()).
// Either way the app still knows what it has without the payload running.
http::Response Transport::library_report() const
{
    std::string games = "[";
    bool first = true;
    std::vector<AppDbRow> rows;
    std::string app_db_error;
    const bool app_db_ok = read_app_db("/system_data/priv/mms/app.db", &rows, &app_db_error);
    int app_db_games = 0;
    if (app_db_ok)
    {
        for (const AppDbRow &row : rows)
        {
            if (row.app_type != 1) // not a real game: a system tile, the store, a streaming app
                continue;
            ++app_db_games;
            const std::string platform = row.title_id.compare(0, 4, "CUSA") == 0   ? "ps4"
                                          : row.title_id.compare(0, 4, "PPSA") == 0 ? "ps5"
                                                                                    : "unknown";
            // No folder walked here, so no file to point at: the conventional path, in the
            // same shape the folder scan below would have reported for the same title.
            const std::string path = "/user/app/" + row.title_id + "/app.pkg";
            std::string key(64, '0'); // a stable, unique-enough stand-in: nothing here reads it back
            for (std::size_t i = 0; i < row.title_id.size() && i < key.size(); ++i)
                key[i] = row.title_id[i];
            games += (first ? "{" : ",{");
            first = false;
            games += member("titleId", row.title_id) + ",";
            games += member("title", row.title_name.empty() ? row.title_id : row.title_name) + ",";
            games += member("platform", platform) + ",";
            games += member("format", "PKG") + ",";
            games += member("path", path) + ",";
            games += member("sourceKey", key) + ",";
            games += "\"sizeBytes\":" + std::to_string(row.size) + ",";
            games += member("location", install_location(path));
            games += "}";
        }
        log("library: app.db gave " + std::to_string(rows.size()) + " rows, " + std::to_string(app_db_games) +
            " real games (appType 1)");
    }
    else
        log("library: can't read app.db (" + app_db_error + "), falling back to a folder scan");
    if (app_db_games > 0)
        return text(200, "{\"status\":\"ready\",\"message\":\"\",\"busy\":false,\"stale\":false,"
                          "\"checkedAt\":0,\"updatedAt\":0,\"refreshAfter\":0,\"games\":" +
                              games + ",\"action\":null}");
    // Visible on the console (Settings > Catalogue > "Jeux installés détectés") when the count is
    // still 0 after both attempts: Transport::log() isn't wired to anything the person can see, so
    // this is the only way to tell "app.db couldn't be opened" from "it opened but found nothing".
    const std::string app_db_diag = app_db_ok
                                         ? "app.db: " + std::to_string(rows.size()) + " lignes, " +
                                               std::to_string(app_db_games) + " jeux"
                                         : "app.db: " + app_db_error;
    games = "[";
    first = true;
    static const char *const kRoots[] = {"/user/app", "/mnt/ext0/user/app", "/mnt/ext0/ps5/user/app",
                                         "/mnt/ext1/user/app", "/mnt/ext1/ps5/user/app"};
    std::set<std::string> seen;
    // Diagnostic trail (View diagnostics / Save diagnostic report): if a real install still doesn't
    // turn up a "Jouer" button, this says why — a root the console won't even let the app list
    // (sandboxed, wrong mount) looks very different here from one that opens but holds no app.pkg,
    // or ids that don't pass the PPSA/CUSA shape check.
    int opened = 0, entries_seen = 0, id_like = 0, with_pkg = 0;
    for (const char *root : kRoots)
    {
        DIR *dir = opendir(root);
        if (dir == nullptr)
        {
            log(std::string("library: can't open ") + root + " (errno " + std::to_string(errno) + ")");
            continue;
        }
        ++opened;
        int root_entries = 0, root_pkgs = 0;
        while (const dirent *entry = readdir(dir))
        {
            const std::string id = entry->d_name;
            if (id == "." || id == "..")
                continue;
            ++root_entries;
            ++entries_seen;
            if (!plausible_title_id(id))
                continue;
            ++id_like;
            if (!seen.insert(id).second)
                continue;
            const std::string folder = std::string(root) + "/" + id;
            std::string path = folder + "/app.pkg";
            struct stat st{};
            long long size_bytes = 0;
            if (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode))
                size_bytes = static_cast<long long>(st.st_size);
            else
            {
                // This console's own remote installer leaves no app.pkg behind at all — only
                // Sony's PlayGo manifest (app.xml), its own download-piece record (app.json) and
                // a placeholder icon (app.pbm). A fully-installed title still has to be told apart
                // from one still being fetched, so this is read instead of just trusting the folder.
                std::string xml;
                if (!read_file(folder + "/app.xml", &xml) || !playgo_fully_installed(xml))
                {
                    seen.erase(id);
                    continue;
                }
                path = folder; // no single file to point at; the folder itself is what's real
                size_bytes = stat(folder.c_str(), &st) == 0 ? static_cast<long long>(st.st_size) : 0;
            }
            ++with_pkg;
            ++root_pkgs;
            std::string platform = id.compare(0, 4, "CUSA") == 0 ? "ps4" : id.compare(0, 4, "PPSA") == 0 ? "ps5" : "unknown";
            std::string title;
            read_param(root, id, &title, &platform);
            std::string key(64, '0'); // a stable, unique-enough stand-in: nothing here reads it back
            for (std::size_t i = 0; i < id.size() && i < key.size(); ++i)
                key[i] = id[i];
            games += (first ? "{" : ",{");
            first = false;
            games += member("titleId", id) + ",";
            games += member("title", title.empty() ? id : title) + ",";
            games += member("platform", platform) + ",";
            games += member("format", "PKG") + ",";
            games += member("path", path) + ",";
            games += member("sourceKey", key) + ",";
            games += "\"sizeBytes\":" + std::to_string(size_bytes) + ",";
            games += member("location", install_location(path));
            games += "}";
        }
        closedir(dir);
        log(std::string(root) + ": " + std::to_string(root_entries) + " entries, " + std::to_string(root_pkgs) +
            " with an app.pkg");
    }
    const std::string folder_diag = "dossiers: " + std::to_string(opened) + "/" +
                                     std::to_string(sizeof(kRoots) / sizeof(kRoots[0])) + " ouverts, " +
                                     std::to_string(entries_seen) + " entrées, " + std::to_string(id_like) +
                                     " PPSA/CUSA, " + std::to_string(with_pkg) + " confirmés";
    log("library: " + app_db_diag + " | " + folder_diag);
    games += "]";
    // Nothing found by either path: say why, right in the diagnostic row, instead of a silent 0.
    const std::string message = with_pkg > 0 ? "" : app_db_diag + " | " + folder_diag;
    return text(200, "{\"status\":\"ready\",\"message\":" + json::quote(message) +
                          ",\"busy\":false,\"stale\":false,"
                          "\"checkedAt\":0,\"updatedAt\":0,\"refreshAfter\":0,\"games\":" +
                          games + ",\"action\":null}");
}

// The size of the pictures kept on the console; with clear, they are deleted first (they download again when needed).
long long Transport::art_cache_bytes(bool clear)
{
    const std::string folder = dir_ + "/art";
    long long total = 0;
    if (DIR *dir = opendir(folder.c_str()))
    {
        while (const dirent *entry = readdir(dir))
        {
            const std::string name = entry->d_name;
            if (name == "." || name == "..")
                continue;
            const std::string path = folder + "/" + name;
            struct stat info;
            if (stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode))
            {
                if (clear)
                    std::remove(path.c_str());
                else
                    total += static_cast<long long>(info.st_size);
            }
        }
        closedir(dir);
    }
    return total;
}

http::Response Transport::forward(const http::Request &request)
{
    const std::string &p = request.path;
    if (request.method == "POST" && p == "/api/v1/downloads")
        return install(request);
    if (request.method == "POST" && p == "/api/v1/settings/sounds")
    {
        json::Value body;
        json::parse(request.body, &body);
        bool off;
        int volume;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!ps4_loaded_)
            {
                std::string sounds;
                if (read_file(dir_ + "/sounds.txt", &sounds) && sounds.size() >= 3)
                {
                    sounds_off_ = sounds[0] == '1';
                    sound_volume_ = std::max(0, std::min(100, std::atoi(sounds.c_str() + 2)));
                }
            }
            sounds_off_ = body.flag("soundsOff", sounds_off_);
            sound_volume_ = std::max(0, std::min(100, static_cast<int>(body.number("soundVolume", sound_volume_))));
            off = sounds_off_;
            volume = sound_volume_;
        }
        write_file(dir_ + "/sounds.txt", std::string(off ? "1 " : "0 ") + std::to_string(volume) + "\n");
        return text(200, std::string("{\"soundsOff\":") + (off ? "true" : "false") + ",\"soundVolume\":" + std::to_string(volume) + "}");
    }
    if (request.method == "POST" && p == "/api/v1/settings/ps4")
    {
        json::Value body;
        json::parse(request.body, &body);
        const bool hidden = body.flag("ps4Hidden", false);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ps4_hidden_ = hidden;
            ps4_loaded_ = true;
        }
        write_file(dir_ + "/ps4-hidden.txt", hidden ? "1\n" : "0\n");
        return text(200, std::string("{\"ps4Hidden\":") + (hidden ? "true" : "false") + "}");
    }
    if (request.method == "POST" && p == "/api/v1/settings/art-cache")
        return text(200, "{\"bytes\":" + std::to_string(art_cache_bytes(true)) + "}");
    if (request.method == "GET")
    {
        // The console installs the game itself, where it chooses: one place, always with room.
        if (p == "/api/v1/storage")
            return text(200, storage_json());
        if (p == "/api/v1/settings/art-cache")
            return text(200, "{\"bytes\":" + std::to_string(art_cache_bytes(false)) + "}");
        if (p == "/api/v1/downloads" || p == "/api/v1/updates" || p == "/api/v1/game-updates")
            return text(200, "[]");
    }
    return text(404, "{\"error\":\"This is not available here.\"}");
}

// A download: the file's address is given to the console's installer, which downloads and installs it.
http::Response Transport::install(const http::Request &request)
{
    json::Value body;
    if (!json::parse(request.body, &body))
        return text(400, "{\"error\":\"Unreadable request.\"}");
    const std::string release = body.text("releaseId");
    std::string url, name, icon;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Entry &e : entries_)
            if (e.id == release)
            {
                url = e.url;
                name = e.title.empty() ? e.filename : e.title;
                icon = e.cover;
                break;
            }
    }
    if (url.empty())
        return text(404, "{\"error\":\"This file is not in the server's index any more.\"}");
    return submit_install(release, url, name, icon, false);
}

// Tells the server a release was handed to the installer, so it can count it ("downloadCount" in the
// catalogue, read back as the "Downloads" fact on the game's page). release_id is the catalogue's
// "atlas-<file id>" form; the server's own id (and its downloads.json) drops that prefix.
void Transport::report_download(const std::string &release_id)
{
    std::string url;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        url = nas_url_;
    }
    constexpr const char *kMarker = "r=nas";
    const std::size_t pos = url.find(kMarker);
    if (pos == std::string::npos)
        return;
    const std::string file_id = starts_with(release_id, "atlas-") ? release_id.substr(6) : release_id;
    if (file_id.empty())
        return;
    url.replace(pos, std::strlen(kMarker), "r=downloaded&id=" + file_id);
    fetch_(url, 5, 256, std::string());
}

// Hands a package's address to the one-shot installer payload and waits for its answer.
http::Response Transport::submit_install(const std::string &release, std::string url, std::string name, std::string icon,
                                         bool allow_https, bool wait)
{
    // The console downloads over plain http; a server address with the default https port is also served on 80.
    if (starts_with(url, "https://") && !allow_https)
    {
        const std::size_t host_end = url.find('/', 8);
        const std::string host = url.substr(8, host_end == std::string::npos ? std::string::npos : host_end - 8);
        if (host.find(':') != std::string::npos)
            return text(409, "{\"error\":\"The console needs a plain http address for this file.\"}");
        url = "http://" + url.substr(8);
    }
    if (!starts_with(url, "http://") && !(allow_https && starts_with(url, "https://")))
        return text(409, "{\"error\":\"The file address is neither http nor https.\"}");

    // The first bytes of the package say what it is: a PS4 package carries its content id at 0x40.
    std::string content_id;
    const http::Response head = fetch_(url, 15, 4096, "0-1087");
    if (head.error.empty() && head.status == 206 && head.body.size() >= 0x64 && head.body.compare(0, 4, "\x7f" "CNT") == 0)
        content_id = head.body.substr(0x40, 36);
    else
        log("probe " + url + ": status " + std::to_string(head.status) + " " + head.error);
    if (content_id.empty() && release == "geode-app")
        content_id = "UP9000-PPSA99178_00-GEODETV000000001"; // the app replaces itself: name the title it replaces
    for (char &c : content_id)
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    for (char &c : name)
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    if (starts_with(icon, "https://") && icon.find(':', 8) == std::string::npos)
        icon = "http://" + icon.substr(8);
    if (!starts_with(icon, "http://") || icon.find_first_of("\t\r\n") != std::string::npos)
        icon.clear();

    const std::string id = release.substr(0, 40);
    const std::string request_path = dir_ + "/install-request.txt", result_path = dir_ + "/install-result.txt";
    std::remove(result_path.c_str());
    if (!write_file(request_path, id + "\t" + url + "\t" + content_id + "\t" + name + "\t" + icon + "\n"))
        return text(409, "{\"error\":\"The install request could not be written.\"}");
    if (starter_ == nullptr)
        return text(409, "{\"error\":\"The installer cannot be started here.\"}");
    const long long began = now_seconds();
    const starter::Result started = starter_->start();
    log("installer sent for " + name + ": " + started.detail);
    if (started.outcome != starter::Outcome::sent)
        return text(409, "{\"error\":" + json::quote(started.detail.empty() ? "The installer could not be started." : started.detail) + "}");

    // The installer has the file now: tell the server, so "Downloads" on the game's page (and the
    // admin pages) can count it. Fire-and-forget - the download itself does not wait on this, and a
    // failed or unreachable server just means the count doesn't go up this time.
    report_download(id);

    // The app's own update: the console cannot replace a running app, so the app closes and the installer
    // waits for it (see the payload); nobody is left to read the answer.
    if (!wait)
        return text(201, "{\"id\":" + json::quote(id) + "}");
    // The installer answers within a few seconds, then ends.
    std::string answer;
    for (int i = 0; i < 50 && answer.empty(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        std::string text_in;
        if (read_file(result_path, &text_in) && text_in.find('\n') != std::string::npos)
            answer = text_in;
    }
    log("installer answered after " + std::to_string(now_seconds() - began) + " s: " + answer.substr(0, 200));
    if (answer.empty()) // the request is sent; the console just has not been heard from yet
        return text(201, "{\"id\":" + json::quote(id) + "}");
    std::string state, message;
    {
        const std::size_t first = answer.find('\t');
        const std::size_t second = first == std::string::npos ? first : answer.find('\t', first + 1);
        const std::size_t third = second == std::string::npos ? second : answer.find('\t', second + 1);
        if (third != std::string::npos)
        {
            state = answer.substr(first + 1, second - first - 1);
            message = answer.substr(third + 1);
            message = message.substr(0, message.find('\n'));
        }
    }
    if (state == "accepted")
        return text(201, "{\"id\":" + json::quote(id) + "}");
    return text(409, "{\"error\":" + json::quote(message.empty() ? "The console refused the package." : message) + "}");
}

// --- The app's own update: the newest GitHub release, looked up by the app, installed by the payload ---

namespace
{
constexpr const char *kAppFeed = "https://api.github.com/repos/TOSanthony/orbit-atlas/releases?per_page=1";
constexpr const char *kAppReleases = "https://github.com/TOSanthony/orbit-atlas/releases/download/";
} // namespace


bool Transport::check_app_release()
{
    std::string error;
    std::string version, url, checksum;
    double size = 0.0;
    const http::Response r = fetch_(kAppFeed, 30, 262144, std::string());
    json::Value doc;
    if (!r.error.empty() || r.status != 200 || !json::parse(r.body, &doc))
        error = r.error.empty() ? "GitHub did not answer (HTTP " + std::to_string(r.status) + ")." : r.error;
    else
    {
        // The release is the newest one; its tag ends with the build number, which is the middle part of the
        // app's content version (01.168.000), so it reads as 1.168.0.
        const json::Value &release = doc.is_array() && !doc.items().empty() ? doc.items().front() : doc;
        const std::string tag = release.text("tag_name");
        const std::size_t dash = tag.rfind('-');
        if (dash != std::string::npos && dash + 1 < tag.size() && tag.size() - dash < 7 &&
            tag.find_first_not_of("0123456789", dash + 1) == std::string::npos)
            version = "1." + std::to_string(std::atoi(tag.c_str() + dash + 1)) + ".0";
        for (const json::Value &file : release["assets"].items())
        {
            const std::string name = file.text("name");
            if (name.size() > 10 && name.compare(0, 6, "Geode-") == 0 && name.compare(name.size() - 4, 4, ".pkg") == 0)
            {
                url = file.text("browser_download_url");
                checksum = file.text("digest");
                if (checksum.compare(0, 7, "sha256:") == 0)
                    checksum = checksum.substr(7);
                size = file.number("size");
                break;
            }
        }
        if (version.empty() || url.compare(0, std::strlen(kAppReleases), kAppReleases) != 0 || url.find_first_of("?# \\") != std::string::npos)
            error = "The release on GitHub has no Géode package.";
    }
    std::lock_guard<std::mutex> lock(mutex_);
    app_checked_ = static_cast<double>(std::time(nullptr)); // the screen compares with the real clock
    app_error_ = error;
    app_phase_ = error.empty() ? "checked" : "error";
    if (error.empty())
    {
        app_latest_ = version;
        app_url_ = url;
        app_checksum_ = checksum;
        app_size_ = size;
    }
    return error.empty();
}

std::string Transport::app_status_json() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::string out = "{\"available\":true,\"installed\":\"none\",\"busy\":" + std::string(app_download_busy_ ? "true" : "false");
    out += ",\"phase\":" + json::quote(app_phase_);
    out += ",\"error\":" + json::quote(app_error_);
    out += ",\"latestVersion\":" + json::quote(app_latest_);
    out += ",\"checksum\":" + json::quote(app_checksum_);
    out += ",\"size\":" + std::to_string(static_cast<long long>(app_size_));
    out += ",\"received\":" + std::to_string(static_cast<long long>(app_received_.load()));
    out += ",\"checkedAt\":" + std::to_string(static_cast<long long>(app_checked_));
    out += ",\"updateAvailable\":" + std::string(app_latest_.empty() ? "false" : "true");
    return out + "}";
}

http::Response Transport::tv_app(const http::Request &request)
{
    if (request.method == "POST")
    {
        json::Value body;
        json::parse(request.body, &body);
        const std::string action = body.text("action");
        if (action == "check")
            check_app_release();
        else if (action == "install")
        {
            // Every way tried of replacing this exact, already-installed package from inside the app
            // crashed the console shortly afterwards on real hardware - a one-shot escalated payload
            // (several variants), a persistent resident service modelled on etaHEN's own package
            // installer, and even Package Installer itself once Géode had been launched since the
            // console's last restart (closing cleanly first changes nothing - only a full restart,
            // with Géode never reopened before the install, let Package Installer finish safely).
            // Parked for now: just point at Package Installer, which is proven safe when used that
            // way, rather than risk another crash trying to do this automatically.
            if (app_url_.empty() && !check_app_release())
            {
                std::lock_guard<std::mutex> lock(mutex_);
                return text(409, "{\"error\":" + json::quote(app_error_) + "}");
            }
            std::lock_guard<std::mutex> lock(mutex_);
            app_phase_ = "manual";
            app_error_ = "Version " + app_latest_ +
                         " is ready. Install it with Package Installer instead of this app: " + app_url_;
        }
    }
    return text(200, app_status_json());
}

// Sends the persistent self-update service's own ELF (installer/geode_updated.c) through the loader.
// Its own lock file makes this harmless when a copy is already running: the new one just exits.
// A first version of this talked to the service over a Unix socket in this app's own folder instead
// of files; the service itself started and escalated correctly, but every connection the app made to
// it arrived with zero bytes of data - evidently a socket connection does not cross this sandbox
// boundary the way a plain file read or write does, even though both ends resolve to the same
// directory. Files are what is actually proven to work in this project, so that is what this uses
// now, same as every other exchange with a payload here.
void Transport::ensure_updater_running()
{
    if (updater_starter_ == nullptr)
    {
        log("self-update service: no starter configured here, cannot start it");
        return;
    }
    const starter::Result started = updater_starter_->start();
    log("self-update service: " + started.detail);
}

// Downloads the release package into this app's own storage (not the NAS), reporting progress in
// app_received_ as it goes, then hands the local file to the persistent self-update service, through
// the same request-file mechanism every other exchange with a payload in this project already uses,
// and closes the app so the console can replace it. Runs on its own thread; nothing here blocks the
// rest of the app. Falls back to pointing at Package Installer if that service does not answer -
// installing through this app's own, one-shot, escalated payload call reliably crashed the console on
// real hardware (see geode_install.c's history), which is why this now goes through the persistent
// service instead, modelled on etaHEN's own package installer.
void Transport::download_app_update(std::string url, double expected)
{
    // This app's own folder: the only place it can reliably write to, and the one the self-update
    // service also resolves (from outside the sandbox) to find the downloaded file and its requests.
    const std::string local = dir_ + "/geode-update.pkg";
    const std::string part = local + ".part";
    std::remove(part.c_str());

    std::atomic<bool> done{false};
    std::thread watcher(
        [&]
        {
            while (!done)
            {
                struct stat st{};
                if (::stat(part.c_str(), &st) == 0)
                    app_received_ = static_cast<double>(st.st_size);
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        });
    log("app update: downloading " + url + " to " + local);
    const http::Response file = fetch_(url, 900, 0, "file:" + part);
    done = true;
    watcher.join();

    std::size_t got = 0;
    char magic[4] = {0, 0, 0, 0};
    if (std::FILE *f = std::fopen(part.c_str(), "rb"))
    {
        std::fseek(f, 0, SEEK_END);
        got = static_cast<std::size_t>(std::ftell(f));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(magic, 1, 4, f) != 4)
            got = 0;
        std::fclose(f);
    }
    log("app update: got " + std::to_string(got) + " bytes, status " + std::to_string(file.status) + " " + file.error);
    // A finalized PS5 package starts with this signature (a bare PS4 one would be "\x7fCNT" instead).
    if (!file.error.empty() || file.status != 200 || got < 0x100 || std::memcmp(magic, "\x7f" "FIH", 4) != 0 ||
        (expected > 0.0 && static_cast<double>(got) != expected))
    {
        std::remove(part.c_str());
        std::lock_guard<std::mutex> lock(mutex_);
        app_phase_ = "error";
        app_error_ = file.error.empty() ? "The update could not be downloaded from GitHub." : file.error;
        app_download_busy_ = false;
        return;
    }
    std::remove(local.c_str());
    if (std::rename(part.c_str(), local.c_str()) != 0)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        app_phase_ = "error";
        app_error_ = "The update could not be saved on the console.";
        app_download_busy_ = false;
        return;
    }
    app_received_ = static_cast<double>(got);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        app_phase_ = "installing";
    }

    ensure_updater_running();

    // Writing the request as a temporary file first, then renaming it into place, means the service
    // (polling for this exact name) never sees a half-written one.
    const std::string request_path = dir_ + "/geode-update-request.txt";
    const std::string request_tmp = request_path + ".tmp";
    const std::string ack_path = dir_ + "/geode-update-ack.txt";
    std::remove(ack_path.c_str());
    const std::string content_id = "UP9000-PPSA99178_00-GEODETV000000001"; // the app replaces itself
    const std::string line = "geode-update.pkg\t" + content_id + "\tG\xC3\xA9ode\n";
    bool written = false;
    if (std::FILE *f = std::fopen(request_tmp.c_str(), "wb"))
    {
        written = std::fwrite(line.data(), 1, line.size(), f) == line.size();
        std::fclose(f);
        if (written)
            written = std::rename(request_tmp.c_str(), request_path.c_str()) == 0;
    }

    // The service polls every 300ms; give it a few seconds to pick the request up and answer.
    char ack = 0;
    bool answered = false;
    if (written)
    {
        for (int tries = 0; tries < 50 && !answered; tries++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (std::FILE *f = std::fopen(ack_path.c_str(), "rb"))
            {
                answered = std::fread(&ack, 1, 1, f) == 1;
                std::fclose(f);
            }
        }
        std::remove(ack_path.c_str());
    }
    log(std::string("self-update service: request ") +
        (!written ? "could not be written" : !answered ? "got no answer" : ack == '1' ? "accepted" : "refused"));
    if (!written || !answered || ack != '1')
    {
        std::remove(request_path.c_str());
        std::lock_guard<std::mutex> lock(mutex_);
        app_phase_ = "manual";
        app_error_ = "The self-update service could not be reached. Install version " + app_latest_ +
                     " with Package Installer instead: " + url;
        app_download_busy_ = false;
        return;
    }
    app_download_busy_ = false;
    // The console cannot replace an application while it runs: this closes Géode itself, and the
    // persistent self-update service (already escalated, already waiting for this exact content id)
    // waits for it to actually be gone, then asks the console to install the new package once.
    std::this_thread::sleep_for(std::chrono::seconds(4));
    log("app update: closing so the console can replace it");
    if (quit_)
        quit_();
    else
        std::_Exit(0);
}

namespace
{
// The console's own address on the local network (what its network card would use to reach a neighbour):
// a datagram socket "connected" to a neighbour's address sends nothing, it only picks the interface.
std::string console_address()
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    std::string out;
    sockaddr_in to;
    std::memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    ::inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0)
    {
        sockaddr_in me;
        socklen_t size = sizeof me;
        char text_ip[INET_ADDRSTRLEN] = {0};
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&me), &size) == 0 &&
            ::inet_ntop(AF_INET, &me.sin_addr, text_ip, sizeof text_ip) != nullptr && std::strcmp(text_ip, "0.0.0.0") != 0)
            out = text_ip;
    }
    ::close(fd);
    return out;
}
} // namespace

http::Response Transport::send(const http::Request &request)
{
    const std::string &p = request.path;
    const bool get = request.method == "GET", post = request.method == "POST";
    if (get && p == "/api/v1/system")
    {
        ensure_loaded();
        refresh_index_if_stale();
        return system_report();
    }
    if (get && p == "/api/v1/sources")
        return sources_report();
    if (post && p == "/api/v1/sources")
        return save_sources(request);
    if (p == "/api/v1/catalog/updates" && (get || post))
    {
        // The catalogue is the NAS's index: refreshing is reading it again, right now.
        std::string error;
        if (post)
        {
            bool have;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                have = !nas_url_.empty();
            }
            if (!have)
                error = "No server is set up.";
            else if (refreshing_.exchange(true))
                error = "A refresh is already running.";
            else
            {
                const bool ok = refresh_index();
                refreshing_ = false;
                if (ok)
                    start_prefetch();
                else
                    error = "The server could not be reached.";
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        int games = 0;
        for (const Entry &e : entries_)
            games += e.addon ? 0 : 1;
        const long long checked = indexed_at_ > 0 ? static_cast<long long>(std::time(nullptr)) - (now_seconds() - indexed_at_) : 0;
        return text(200, "{\"available\":true,\"busy\":false,\"cached\":false,\"revision\":" + std::to_string(revision_) +
                             ",\"gameCount\":" + std::to_string(games) + ",\"checkedAt\":" + std::to_string(checked) +
                             ",\"checkAfter\":0,\"error\":" + json::quote(error) + "}");
    }
    if (get && p == "/api/v1/catalog")
        return catalogue(false);
    if (get && p == "/api/v1/addons")
        return catalogue(true);
    if (get && starts_with(p, "/api/v1/art/"))
    {
        const std::string rest = p.substr(12);
        const std::size_t slash = rest.find('/');
        if (slash == std::string::npos)
            return text(404, "{\"error\":\"Unknown picture.\"}");
        return art(rest.substr(0, slash), rest.substr(slash + 1));
    }
    if (p == "/api/v1/favorites" && (get || post))
        return favourites(request);
    if (get && p == "/api/v1/filters")
        return text(200, "[]");
    if (get && p == "/api/v1/open-request")
        return text(200, "{\"gameId\":\"\"}");
    if (get && p == "/api/v1/session")
        // The app is its own session: the pictures are asked for only once it holds a token.
        return text(200, "{\"token\":\"" + std::string(64, '0') + "\",\"pairCode\":\"\",\"address\":" + json::quote(console_address()) + "}");
    if (p == "/api/v1/tv-app" && (get || post))
        return tv_app(request);
    if (p == "/api/v1/library")
        return library_report();
    return forward(request);
}

} // namespace orbit::direct
