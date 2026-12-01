// Orbit Atlas - Finds an Orbit Atlas server on the local network.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Looks at the /24 around the console's own address for a web server that answers
// Orbit Atlas's `api.php?r=ping`, then returns the address of its game index
// (`.../api.php?r=nas`). Blocks for a few seconds: run it on a worker thread.

#pragma once

#include <string>

namespace orbit::atlas
{

// local_ip: the console's dotted IPv4 address. Returns the index address, or "" when none answers.
std::string discover(const std::string &local_ip);

// True when the reply body to `api.php?r=ping` is an Orbit Atlas server's (exposed for tests).
bool is_ping_reply(const std::string &body);

} // namespace orbit::atlas
