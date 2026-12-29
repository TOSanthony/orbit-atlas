// Géode TV app - The titles of the sections.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/themes/clair/look.hpp"
#include "orbit/themes/clair/screens.hpp"

namespace orbit::clair
{

const char *section_title(int section)
{
    switch (section)
    {
    case section::search:
        return /* i18n */ "Search";
    case section::browse:
        return /* i18n */ "Games";
    case section::apps:
        return /* i18n */ "Apps";
    case section::addons:
        return /* i18n */ "Add-ons";
    case section::library:
        return /* i18n */ "Library";
    case section::downloads:
        return /* i18n */ "Downloads";
    case section::updates:
        return /* i18n */ "Updates";
    case section::settings:
        return /* i18n */ "Settings";
    default:
        return /* i18n */ "Discover";
    }
}

} // namespace orbit::clair
