// Test branch: can the app itself install a package, without the Orbit service (payload)?
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The structures and calls are the ones the service uses (backend/package_platform.c).

#include "platform/ps5/install_probe.hpp"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <thread>

extern "C" int sceKernelLoadStartModule(const char *, std::size_t, const void *, unsigned, void *, int *);

namespace probe
{
namespace
{

struct PackageMetadata
{
    const char *uri, *extra_uri, *scenario, *content_id, *name, *icon;
    std::uint64_t reserved[8];
};
struct PackageInfo
{
    char content_id[48];
    int type, platform;
};
struct PlayGo
{
    char languages[30][8], scenarios[64][3], contents[64][48], reserved[6480];
};
struct InstallError
{
    std::int32_t code, version;
    char description[512], type[9];
};
struct InstallStatus
{
    char state[16], source[8];
    std::uint32_t remaining;
    std::uint64_t received, initial_chunk, total;
    std::uint32_t promote;
    InstallError error;
    std::int32_t local_percent;
    bool copy_only;
    char reserved[256];
};

constexpr const char *kDir = "/download0/orbit-store";

void say(Report &report, const char *format, ...) __attribute__((format(printf, 2, 3)));
void say(Report &report, const char *format, ...)
{
    char text[300];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    {
        std::lock_guard<std::mutex> lock(report.mutex);
        report.lines.emplace_back(text);
        if (report.lines.size() > 30)
            report.lines.erase(report.lines.begin());
    }
    std::string path = std::string(kDir) + "/install-probe.log";
    if (std::FILE *f = std::fopen(path.c_str(), "a"))
    {
        std::fprintf(f, "%lld %s\n", static_cast<long long>(std::time(nullptr)), text);
        std::fclose(f);
    }
}

std::string read_line(std::FILE *f)
{
    char buffer[1500] = {};
    if (!std::fgets(buffer, sizeof buffer, f))
        return {};
    std::string line = buffer;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
        line.pop_back();
    return line;
}

void run(Report *report_ptr)
{
    Report &report = *report_ptr;
    std::remove((std::string(kDir) + "/install-probe.log").c_str());
    say(report, "Test: install a package without the service");
    say(report, "uid=%d euid=%d", static_cast<int>(getuid()), static_cast<int>(geteuid()));

    // What this process may write.
    for (const char *dir : {"/data/orbit-store", "/data", "/user/data", "/download0/orbit-store"})
    {
        const std::string probe_path = std::string(dir) + "/.probe-write";
        const int fd = open(probe_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0)
        {
            close(fd);
            unlink(probe_path.c_str());
            say(report, "write %s: OK", dir);
        }
        else
            say(report, "write %s: no (errno %d)", dir, errno);
    }

    const int module = sceKernelLoadStartModule("/system/common/lib/libSceAppInstUtil.sprx", 0, nullptr, 0, nullptr, nullptr);
    say(report, "load libSceAppInstUtil: 0x%08x", static_cast<unsigned>(module));
    using InitFn = int (*)();
    using InstallFn = int (*)(const PackageMetadata *, PackageInfo *, PlayGo *);
    using StatusFn = int (*)(const char *, InstallStatus *);
    auto initialize = reinterpret_cast<InitFn>(dlsym(RTLD_DEFAULT, "sceAppInstUtilInitialize"));
    auto install = reinterpret_cast<InstallFn>(dlsym(RTLD_DEFAULT, "sceAppInstUtilInstallByPackage"));
    auto status = reinterpret_cast<StatusFn>(dlsym(RTLD_DEFAULT, "sceAppInstUtilGetInstallStatus"));
    say(report, "symbols: init=%d install=%d status=%d", initialize != nullptr, install != nullptr, status != nullptr);
    if (!initialize || !install || !status)
    {
        say(report, "RESULT: the installer is not reachable from the app");
        return;
    }
    const int code = initialize();
    say(report, "sceAppInstUtilInitialize: 0x%08x", static_cast<unsigned>(code));

    std::FILE *file = nullptr;
    std::string path;
    for (const char *dir : {"/data/orbit-store", "/download0/orbit-store", "/data", "/download0", "/user/data"})
    {
        path = std::string(dir) + "/install-test.txt";
        file = std::fopen(path.c_str(), "r");
        if (file)
            break;
    }
    if (!file)
    {
        say(report, "No install-test.txt in /data/orbit-store, /download0/orbit-store, /data (line 1 uri, 2 content id, 3 name)");
        return;
    }
    say(report, "read %s", path.c_str());
    const std::string uri = read_line(file), content_id = read_line(file), name = read_line(file);
    std::fclose(file);
    say(report, "package: %s", uri.c_str());
    say(report, "content id: %s", content_id.c_str());

    // The installer's service sees /data through /user/data.
    const std::string shown = uri.compare(0, 6, "/data/") == 0 ? "/user" + uri : uri;
    PackageMetadata meta = {};
    meta.uri = shown.c_str();
    meta.extra_uri = "";
    meta.scenario = "";
    meta.content_id = content_id.c_str();
    meta.name = name.empty() ? "Test" : name.c_str();
    meta.icon = "";
    static PackageInfo info;
    static PlayGo playgo;
    std::memset(&info, 0, sizeof info);
    std::memset(&playgo, 0, sizeof playgo);
    const int result = install(&meta, &info, &playgo);
    say(report, "sceAppInstUtilInstallByPackage: 0x%08x", static_cast<unsigned>(result));
    if (result != 0)
    {
        say(report, "RESULT: the installer refused the package");
        return;
    }
    info.content_id[sizeof info.content_id - 1] = 0;
    const std::string id = info.content_id[0] ? info.content_id : content_id;
    say(report, "accepted, id=%s", id.c_str());
    for (int i = 0; i < 90; ++i)
    {
        sleep(2);
        InstallStatus value = {};
        const int poll = status(id.c_str(), &value);
        value.state[sizeof value.state - 1] = 0;
        say(report, "status 0x%08x state=%s %llu/%llu err=%d", static_cast<unsigned>(poll), value.state,
            static_cast<unsigned long long>(value.received), static_cast<unsigned long long>(value.total), value.error.code);
        if (poll != 0 || !std::strcmp(value.state, "completed") || !std::strcmp(value.state, "error"))
            break;
    }
    say(report, "RESULT: finished, see above");
}

} // namespace

void start(Report &report)
{
    std::thread(run, &report).detach();
}

void draw(orbit::ui::DrawList &list, const orbit::ui::Type &type, Report &report)
{
    list.rounded_rect({60.0f, 60.0f, 1800.0f, 960.0f}, 24.0f, orbit::ui::Color::rgb(0x000000, 0.86f));
    std::lock_guard<std::mutex> lock(report.mutex);
    float y = 130.0f;
    for (const std::string &line : report.lines)
    {
        orbit::ui::text(list, type.regular, line, 100.0f, y, 28.0f, orbit::ui::Color::rgb(0xffffff));
        y += 40.0f;
    }
}

} // namespace probe
