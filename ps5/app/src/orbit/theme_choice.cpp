// Orbit Store TV app - Which theme's screens main.cpp builds (Géode or Clair).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "orbit/theme_choice.hpp"

#include "core/save_file.hpp"

#include <cstdlib>

namespace orbit::theme_choice
{
namespace
{

const Entry kEntries[] = {
    {"geode", /* i18n */ "Géode"},
    {"clair", /* i18n */ "Clair"},
};

std::size_t g_selected = 0; // the choice in effect, so drawing code can show it without a file read

} // namespace

std::size_t selected()
{
    return g_selected;
}

std::size_t count()
{
    return sizeof(kEntries) / sizeof(kEntries[0]);
}

const Entry &entry(std::size_t index)
{
    return kEntries[index < count() ? index : 0];
}

std::size_t find(const std::string &id)
{
    for (std::size_t i = 0; i < count(); ++i)
        if (id == kEntries[i].id)
            return i;
    return 0;
}

std::string path()
{
    const char *over = std::getenv("ORBIT_THEME_FILE");
    return over != nullptr && *over != '\0' ? over : "/download0/orbit-store/theme.cfg";
}

std::size_t load()
{
    // No iostreams or std::filesystem: the console's libc++ has no locale support.
    std::string id;
    if (!hui::save::read_file(path(), &id, 256))
        return g_selected = 0;
    const std::size_t end = id.find_first_of("\r\n ");
    return g_selected = find(end == std::string::npos ? id : id.substr(0, end));
}

bool save(std::size_t index)
{
    g_selected = index = index < count() ? index : 0;
    const std::string where = path();
    const std::size_t slash = where.find_last_of('/');
    if (slash != std::string::npos && slash > 0)
    {
        // /data/orbit-store is made one level at a time.
        const std::string folder = where.substr(0, slash);
        const std::size_t parent = folder.find_last_of('/');
        if (parent != std::string::npos && parent > 0)
            hui::save::ensure_directory(folder.substr(0, parent));
        hui::save::ensure_directory(folder);
    }
    return hui::save::write_atomic(where, std::string(entry(index).id) + "\n").empty();
}

} // namespace orbit::theme_choice
