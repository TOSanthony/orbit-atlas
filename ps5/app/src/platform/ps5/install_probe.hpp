// Test branch: can the app itself install a package, without the Orbit service (payload)?
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads /download0/orbit-store/install-test.txt (line 1: the package, a file path or an http URL; line 2: its
// content id; line 3: a name), then calls the console's package installer from this very process and reports
// every step on screen and in /download0/orbit-store/install-probe.log.

#pragma once

#include "orbit/ui.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace probe
{

struct Report
{
    std::mutex mutex;
    std::vector<std::string> lines;
};

// Starts the test on its own thread.
void start(Report &report);
// An overlay with the report's lines over the whole screen.
void draw(orbit::ui::DrawList &list, const orbit::ui::Type &type, Report &report);

} // namespace probe
