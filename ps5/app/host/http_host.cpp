// Orbit Store TV app - the preview's network: none (the console build uses libcurl).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yt/http.hpp"

namespace yt::http
{
Response perform(const Request &)
{
    Response response;
    response.error = "no network in the preview";
    return response;
}
} // namespace yt::http
