#include "orbit/download_settings.hpp"
// Orbit Store TV app - Typed calls to the Orbit backend's local API v1.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/api.hpp"
#include "orbit/i18n.hpp"
#include <algorithm>
#include <cstdio>

namespace orbit::api
{

namespace
{

constexpr std::size_t kArtLimit = 24u << 20;

} // namespace

bool safe_path_segment(std::string_view value)
{
    if (value.empty() || value.size() > 128)
        return false;
    for (const char c : value)
    {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok)
            return false;
    }
    return value != "." && value != "..";
}

http::Response Client::send(const char *method, std::string path, std::string body,
                            std::size_t max_bytes)
{
    http::Request request;
    request.method = method;
    request.path = std::move(path);
    request.body = std::move(body);
    request.bearer = token_;
    request.max_bytes = max_bytes;
    http::Response response = transport_.send(request);
    // Sign-ins and the ntfy password travel in bodies: none outlives its request.
    std::fill(request.body.begin(), request.body.end(), '\0');
    return response;
}

template <typename T> bool Client::fail(const http::Response &response, Result<T> *result)
{
    result->status = response.status;
    result->retry_after = response.retry_after;
    if (!response.error.empty())
    {
        result->error = response.error;
        return true;
    }
    if (response.status >= 200 && response.status < 300)
        return false;
    // The backend explains every refusal as {"error": "..."}.
    json::Value value;
    if (json::parse(response.body, &value) && !value.text("error").empty())
        result->error = value.text("error");
    else
        result->error = tr("The service could not complete this request.");
    return true;
}

Result<System> Client::system()
{
    Result<System> result;
    const http::Response response = send("GET", "/api/v1/system");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_system(value);
    return result;
}

Result<Sources> Client::sources()
{
    Result<Sources> result;
    const http::Response response = send("GET", "/api/v1/sources");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_sources(value);
    return result;
}

Result<Debrid> Client::debrid()
{
    Result<Debrid> result;
    const http::Response response = send("GET", "/api/v1/debrid");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = "The service sent a response that couldn’t be read.";
    else
        result.value = parse_debrid(value);
    return result;
}

Result<std::vector<Release>> Client::catalog()
{
    Result<std::vector<Release>> result;
    const http::Response response = send("GET", "/api/v1/catalog", {}, 16u << 20);
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_catalog(value);
    return result;
}

Result<std::vector<Release>> Client::addons()
{
    Result<std::vector<Release>> result;
    const http::Response response = send("GET", "/api/v1/addons", {}, 16u << 20);
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_catalog(value);
    return result;
}

Result<BrowserSession> Client::browser_request(std::string body)
{
    Result<BrowserSession> result;
    const bool read = body.empty();
    const auto response = send(read ? "GET" : "POST", "/api/v1/browser", std::move(body), 16384);
    if (fail(response, &result)) return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object() ||
        (value.text("state") != "idle" && value.text("state") != "opening" &&
         value.text("state") != "waiting" && value.text("state") != "waiting-link" &&
         value.text("state") != "validating" &&
         value.text("state") != "queued" && value.text("state") != "failed" &&
         value.text("state") != "cancelled") ||
        (value.flag("active") && value.text("id").empty()))
        result.error = tr("The service sent a response that couldn’t be read.");
    else result.value = parse_browser_session(value);
    return result;
}

Result<BrowserSession> Client::browser_session() { return browser_request(); }

Result<BrowserSession> Client::start_browser(std::string_view release_id, std::string_view storage_id, std::string_view client_id, bool account, bool check_account)
{
    std::string body = "{\"action\":\"start\",\"releaseId\":" + json::quote(release_id) +
                       ",\"storageId\":" + json::quote(storage_id) + ",\"returnTarget\":\"native\"";
    if (account) body = "{\"action\":\"viking-account\",\"returnTarget\":\"native\"";
    if (account && check_account) body = "{\"action\":\"viking-check\",\"returnTarget\":\"native\"";
    if (!client_id.empty()) body += ",\"nativeDialog\":true,\"clientId\":" + json::quote(client_id);
    return browser_request(body + "}");
}

Result<BrowserSession> Client::browser_opened(std::string_view session_id, std::string_view client_id)
{
    return browser_request("{\"action\":\"opened\",\"id\":" + json::quote(session_id) +
                           ",\"clientId\":" + json::quote(client_id) + "}");
}

Result<BrowserSession> Client::cancel_browser(std::string_view session_id, std::string_view client_id,
                                            std::string_view failure, int error_code)
{
    std::string body = "{\"action\":\"cancel\",\"id\":" + json::quote(session_id);
    if (!failure.empty()) body += ",\"clientId\":" + json::quote(client_id) +
        ",\"nativeFailure\":" + json::quote(failure) + ",\"errorCode\":" + std::to_string(error_code);
    return browser_request(body + "}");
}

Result<Session> Client::session()
{
    Result<Session> result;
    const http::Response response = send("GET", "/api/v1/session");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || value.text("token").size() != 64)
        result.error = tr("The service did not open a console session.");
    else
        result.value = parse_session(value);
    return result;
}

Result<std::vector<Drive>> Client::storage()
{
    Result<std::vector<Drive>> result;
    const http::Response response = send("GET", "/api/v1/storage");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_storage(value);
    return result;
}

Result<std::string> Client::open_request()
{
    Result<std::string> result;
    const http::Response response = send("GET", "/api/v1/open-request");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = value.text("gameId");
    return result;
}

Result<std::vector<std::string>> Client::favourites()
{
    Result<std::vector<std::string>> result;
    const http::Response response = send("GET", "/api/v1/favorites");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_favourites(value);
    return result;
}

Result<std::vector<SavedFilter>> Client::saved_filters()
{
    Result<std::vector<SavedFilter>> result;
    const http::Response response = send("GET", "/api/v1/filters");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_saved_filters(value);
    return result;
}

Result<std::vector<SavedFilter>> Client::change_saved_filters(std::string body)
{
    Result<std::vector<SavedFilter>> result;
    const http::Response response = send("POST", "/api/v1/filters", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_array())
        result.value = parse_saved_filters(value);
    else
        result.error = tr("The service sent a response that couldn’t be read.");
    return result;
}

Result<std::vector<std::string>> Client::set_favourite(std::string_view game_id, bool favourite)
{
    Result<std::vector<std::string>> result;
    std::string body = "{\"gameId\":";
    body += json::quote(game_id);
    body += favourite ? ",\"favorite\":true}" : ",\"favorite\":false}";
    const http::Response response = send("POST", "/api/v1/favorites", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_array())
        result.value = parse_favourites(value);
    return result;
}

Result<LibrarySnapshot> Client::library(bool refresh)
{
    Result<LibrarySnapshot> result;
    const http::Response response =
        refresh ? send("POST", "/api/v1/library", "{}") : send("GET", "/api/v1/library");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_library(value);
    return result;
}

Result<FileListing> Client::files_list(const std::string &storage_id, const std::string &path)
{
    Result<FileListing> result;
    const http::Response response = send("POST", "/api/v1/files/list",
                                         "{\"storageId\":" + json::quote(storage_id) + ",\"path\":" + json::quote(path) + "}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_file_listing(value);
    return result;
}

namespace
{

// {operation: ...} or {operation: null}: an empty id is no operation.
void read_operation(const http::Response &response, Result<FileOperation> *result)
{
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result->error = tr("The service sent a response that couldn’t be read.");
    else
        parse_file_operation(value, &result->value);
}

} // namespace

Result<FileOperation> Client::files_status()
{
    Result<FileOperation> result;
    const http::Response response = send("GET", "/api/v1/files/status");
    if (!fail(response, &result))
        read_operation(response, &result);
    return result;
}

Result<FileOperation> Client::files_action(const FileRequest &request)
{
    Result<FileOperation> result;
    std::string body = "{\"action\":" + json::quote(request.action);
    const auto field = [&body](const char *key, const std::string &value)
    {
        if (!value.empty())
            body += std::string(",\"") + key + "\":" + json::quote(value);
    };
    field("storageId", request.storage_id);
    if (!request.storage_id.empty())
        body += ",\"path\":" + json::quote(request.path); // "" is a drive's top
    field("name", request.name);
    field("toStorageId", request.to_storage_id);
    if (!request.to_storage_id.empty())
        body += ",\"toPath\":" + json::quote(request.to_path);
    field("id", request.id);
    body += "}";
    const http::Response response = send("POST", "/api/v1/files/action", body);
    if (!fail(response, &result))
        read_operation(response, &result);
    return result;
}

Result<LibrarySnapshot> Client::library_action(const LibraryRequest &request)
{
    Result<LibrarySnapshot> result;
    std::string body = "{\"action\":";
    body += json::quote(request.action);
    if (!request.title_id.empty())
    {
        body += ",\"titleId\":";
        body += json::quote(request.title_id);
    }
    if (!request.source_key.empty())
    {
        body += ",\"sourceKey\":";
        body += json::quote(request.source_key);
    }
    if (request.confirmed)
        body += ",\"confirmed\":true";
    body += ",\"requestId\":";
    body += json::quote(request.request_id);
    body += "}";
    const http::Response response = send("POST", "/api/v1/library/actions", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_library(value);
    return result;
}

Result<std::vector<Job>> Client::downloads()
{
    Result<std::vector<Job>> result;
    const http::Response response = send("GET", "/api/v1/downloads");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_array())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_jobs(value);
    return result;
}

Result<std::string> Client::create_download(std::string_view release_id,
                                            std::string_view storage_id, bool torbox)
{
    Result<std::string> result;
    std::string body = "{\"releaseId\":";
    body += json::quote(release_id);
    body += ",\"storageId\":";
    body += json::quote(storage_id);
    if (torbox)
        body += ",\"delivery\":\"torbox\"";
    body += "}";
    const http::Response response = send("POST", "/api/v1/downloads", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.text("id");
    return result;
}

Result<std::vector<Job>> Client::job_action(std::string_view job_id, std::string_view action,
                                            bool delete_partial)
{
    Result<std::vector<Job>> result;
    if (!safe_path_segment(job_id) || !safe_path_segment(action))
    {
        result.error = tr("Unknown download action.");
        return result;
    }
    std::string path = "/api/v1/downloads/";
    path += job_id;
    path += '/';
    path += action;
    const http::Response response =
        send("POST", std::move(path), delete_partial ? "{\"deletePartial\":true}" : "{}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_array())
        result.value = parse_jobs(value);
    return result;
}

Result<std::vector<Job>> Client::clear_history(std::string_view status)
{
    Result<std::vector<Job>> result;
    if (status != "complete" && status != "cancelled")
    {
        result.error = tr("Unknown download action.");
        return result;
    }
    const http::Response response =
        send("POST", "/api/v1/downloads/clear-history", "{\"status\":" + json::quote(status) + "}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_array())
        result.value = parse_jobs(value);
    return result;
}

Result<Art> Client::art(std::string_view game_id, ArtKind kind)
{
    Result<Art> result;
    if (!safe_path_segment(game_id))
    {
        result.error = tr("Unknown game.");
        return result;
    }
    std::string path = "/api/v1/art/";
    path += game_id;
    switch (kind)
    {
    case ArtKind::cover: path += "/cover"; break;
    case ArtKind::hero:
    case ArtKind::thumbnail: path += "/hero"; break;
    default: path += "/shot" + std::to_string(media_number(kind)); break;
    }
    const http::Response response = send("GET", std::move(path), {}, kArtLimit);
    if (fail(response, &result))
        return result;
    if (response.status == 202)
    {
        result.value.pending = true;
        return result;
    }
    result.value.bytes = response.body;
    result.value.content_type = response.content_type;
    return result;
}

namespace
{

std::string update_body(const Client::UpdateRequest &request)
{
    std::string body = "{\"action\":";
    body += json::quote(request.action);
    if (!request.version.empty())
    {
        body += ",\"version\":";
        body += json::quote(request.version);
    }
    if (!request.checksum.empty())
    {
        body += ",\"checksum\":";
        body += json::quote(request.checksum);
    }
    if (request.automatic)
        body += ",\"automatic\":true";
    if (request.confirmed)
        body += ",\"confirmed\":true";
    body += "}";
    return body;
}

} // namespace

Result<Sources> Client::save_sources(const std::vector<std::string> &enabled, int notice_version,
                                     const std::optional<std::string> &nas_url)
{
    Result<Sources> result;
    std::string body = "{\"enabled\":[";
    for (std::size_t i = 0; i < enabled.size(); ++i)
    {
        if (i > 0)
            body += ",";
        body += json::quote(enabled[i]);
    }
    body += "],\"acknowledged\":true,\"noticeVersion\":";
    body += std::to_string(notice_version);
    if (nas_url)
        body += ",\"nasUrl\":" + json::quote(*nas_url);
    body += "}";
    const http::Response response = send("POST", "/api/v1/sources", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_sources(value);
    return result;
}

Result<std::string> Client::set_preferred_storage(std::string_view storage_id)
{
    Result<std::string> result;
    std::string body = "{\"storageId\":";
    body += json::quote(storage_id);
    body += "}";
    const http::Response response = send("POST", "/api/v1/storage/preferred", std::move(body));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.text("preferredStorage");
    return result;
}

Result<int> Client::set_download_recovery(int field, int number)
{
    Result<int> result;
    if (field < 0 || field >= static_cast<int>(download_settings.size())) { result.error = tr("Could not save the setting."); return result; }
    const auto &setting = download_settings[field];
    if (number < setting.min || number > setting.max) { result.error = tr("Could not save the setting."); return result; }
    const http::Response response = send("POST", "/api/v1/settings/downloads",
        "{\"" + std::string(setting.key) + "\":" + std::to_string(number) + "}");
    if (fail(response, &result)) return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value[setting.key].is_number() || value[setting.key].as_number() != number)
        result.error = tr("Update the download service to change this here.");
    else result.value = number;
    return result;
}

Result<int> Client::set_download_connections(int connections)
{
    Result<int> result;
    if (connections < 1 || connections > 64) { result.error = tr("Choose 1 to 64 connections per download."); return result; }
    const http::Response response = send("POST", "/api/v1/settings/downloads",
        "{\"downloadConnections\":" + std::to_string(connections) + "}");
    if (fail(response, &result)) return result;
    json::Value value;
    const auto saved = json::parse(response.body, &value) ? value["downloadConnections"].as_int() : 0;
    if (saved < 1 || saved > 64) result.error = tr("Could not save the setting.");
    else result.value = static_cast<int>(saved);
    return result;
}

Result<int> Client::set_download_limit(int limit)
{
    Result<int> result;
    if (limit < 1 || limit > 8) { result.error = tr("Choose a whole number from 1 to 8."); return result; }
    const http::Response response = send("POST", "/api/v1/settings/downloads",
        "{\"concurrentDownloads\":" + std::to_string(limit) + "}");
    if (fail(response, &result)) return result;
    json::Value value;
    if (!json::parse(response.body, &value) || value["concurrentDownloads"].as_int() < 1 ||
        value["concurrentDownloads"].as_int() > 8)
        result.error = tr("Could not save the setting.");
    else result.value = static_cast<int>(value["concurrentDownloads"].as_int());
    return result;
}

Result<bool> Client::set_download_notifications(bool enabled)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/notifications",
                                         enabled ? "{\"downloadNotifications\":true}" : "{\"downloadNotifications\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.flag("downloadNotifications", enabled);
    return result;
}

Result<DiagnosticsReport> Client::diagnostics()
{
    Result<DiagnosticsReport> result;
    const http::Response response = send("GET", "/api/v1/diagnostics");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
    {
        result.error = tr("The service sent a response that couldn’t be read.");
        return result;
    }
    DiagnosticsReport &report = result.value;
    report.known = true;
    report.version = value.text("version");
    report.platform = value.text("platform");
    report.state_healthy = value.flag("stateHealthy", true);
    report.launcher_status = value["launcher"].text("status");
    const auto events = [](const json::Value &list)
    {
        std::vector<DiagnosticEvent> out;
        for (const json::Value &e : list.items())
        {
            DiagnosticEvent event;
            event.at = e["at"].as_number();
            event.download = static_cast<long long>(e["download"].as_int());
            event.phase = e.text("phase");
            event.status = e.text("status");
            event.reason = e.text("reason");
            event.provider = e.text("provider");
            event.received = e["received"].as_number();
            event.total = e["total"].as_number();
            event.http_status = static_cast<int>(e["httpStatus"].as_int());
            event.result = static_cast<int>(e["result"].as_int());
            out.push_back(std::move(event));
        }
        return out;
    };
    report.downloads = events(value["downloads"]);
    report.events = events(value["events"]);
    return result;
}

Result<std::array<bool, 5>> Client::set_notification_event(int index, bool on)
{
    Result<std::array<bool, 5>> result;
    if (index < 0 || index >= 5)
    {
        result.error = tr("Could not save the setting.");
        return result;
    }
    const std::string body = std::string("{\"events\":{") + json::quote(kNotificationEvents[index].name) +
                             (on ? ":true}}" : ":false}}");
    const http::Response response = send("POST", "/api/v1/settings/notifications", body);
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value["events"].is_object())
    {
        result.error = tr("Could not save the setting.");
        return result;
    }
    for (std::size_t i = 0; i < result.value.size(); ++i)
        result.value[i] = value["events"].flag(kNotificationEvents[i].name, true);
    return result;
}

Result<std::string> Client::save_diagnostics(const std::string &version, const std::string &language,
                                             const std::string &interface)
{
    Result<std::string> result;
    const std::string body = "{\"client\":{\"app\":\"tv\",\"version\":" + json::quote(version) +
                             ",\"language\":" + json::quote(language) + ",\"interface\":" +
                             json::quote(interface) + "}}";
    const http::Response response = send("POST", "/api/v1/diagnostics/export", body);
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.text("path");
    return result;
}

Result<bool> Client::set_auto_install_packages(bool enabled)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/installation",
                                         enabled ? "{\"autoInstallPackages\":true}" : "{\"autoInstallPackages\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.flag("autoInstallPackages", enabled);
    return result;
}

Result<bool> Client::set_delete_packages(bool enabled)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/installation",
                                         enabled ? "{\"deletePackages\":true}" : "{\"deletePackages\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value))
        result.value = value.flag("deletePackages", enabled);
    return result;
}

namespace
{
Result<NtfySettings> ntfy_reply(const http::Response &response)
{
    Result<NtfySettings> result;
    result.status = response.status;
    result.retry_after = response.retry_after;
    json::Value value;
    if (!response.error.empty())
        result.error = response.error;
    else if (response.status < 200 || response.status >= 300)
        result.error = json::parse(response.body, &value) && !value.text("error").empty()
                           ? value.text("error")
                           : std::string(tr("The service could not complete this request."));
    else if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service could not complete this request.");
    else
        result.value = parse_ntfy(value);
    return result;
}
} // namespace

Result<NtfySettings> Client::ntfy()
{
    return ntfy_reply(send("GET", "/api/v1/settings/ntfy"));
}

Result<NtfySettings> Client::save_ntfy(std::string body)
{
    return ntfy_reply(send("POST", "/api/v1/settings/ntfy", std::move(body)));
}

Result<bool> Client::test_ntfy()
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/ntfy/test", "{}");
    if (!fail(response, &result))
        result.value = true;
    return result;
}

Result<double> Client::art_cache(bool clear)
{
    Result<double> result;
    const http::Response response = clear ? send("POST", "/api/v1/settings/art-cache", "{\"clear\":true}")
                                          : send("GET", "/api/v1/settings/art-cache");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value["bytes"].is_number())
    {
        result.error = tr("Could not save the setting.");
        return result;
    }
    result.value = value["bytes"].as_number();
    return result;
}

Result<bool> Client::set_ps4_hidden(bool hidden)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/ps4",
                                         hidden ? "{\"ps4Hidden\":true}" : "{\"ps4Hidden\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.flag("ps4Hidden", hidden) : hidden;
    return result;
}

Result<bool> Client::set_own_dns(bool enabled)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/own-dns",
                                         enabled ? "{\"ownDns\":true}" : "{\"ownDns\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.flag("ownDns", enabled) : enabled;
    return result;
}

Result<bool> Client::set_sounds_off(bool off)
{
    Result<bool> result;
    const http::Response response = send("POST", "/api/v1/settings/sounds",
                                         off ? "{\"soundsOff\":true}" : "{\"soundsOff\":false}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.flag("soundsOff", off) : off;
    return result;
}

Result<int> Client::set_sound_volume(int percent)
{
    Result<int> result;
    const http::Response response =
        send("POST", "/api/v1/settings/sounds", "{\"soundVolume\":" + std::to_string(percent) + "}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? static_cast<int>(value.number("soundVolume", percent)) : percent;
    return result;
}

Result<std::string> Client::set_appearance(const std::string &id)
{
    Result<std::string> result;
    const http::Response response =
        send("POST", "/api/v1/settings/appearance", "{\"appearance\":\"" + id + "\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.text("appearance") : id;
    return result;
}

Result<std::string> Client::set_language(const std::string &code)
{
    Result<std::string> result;
    const http::Response response =
        send("POST", "/api/v1/settings/language", "{\"language\":\"" + code + "\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.text("language") : code;
    return result;
}

Result<std::string> Client::set_keyboard(const std::string &layout)
{
    Result<std::string> result;
    const http::Response response =
        send("POST", "/api/v1/settings/keyboard", "{\"keyboard\":\"" + layout + "\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    result.value = json::parse(response.body, &value) ? value.text("keyboard") : layout;
    return result;
}

namespace
{
// The reply to every /api/v1/archive-account request.
template <typename Send> Result<ArchiveAccount> archive_reply(Send send)
{
    Result<ArchiveAccount> result;
    const http::Response response = send();
    result.status = response.status;
    result.retry_after = response.retry_after;
    if (!response.error.empty())
        result.error = response.error;
    else if (response.status < 200 || response.status >= 300)
    {
        json::Value value;
        result.error = json::parse(response.body, &value) && !value.text("error").empty()
                           ? value.text("error")
                           : std::string(tr("The service could not complete this request."));
    }
    else
    {
        json::Value value;
        if (!json::parse(response.body, &value) || !value.is_object())
            result.error = tr("The service could not complete this request.");
        else
            result.value = parse_archive_account(value);
    }
    return result;
}
} // namespace

Result<ArchiveAccount> Client::archive_account()
{
    return archive_reply([this]() { return send("GET", "/api/v1/archive-account"); });
}

Result<ArchiveAccount> Client::archive_sign_in(const std::string &email, const std::string &password)
{
    return archive_reply(
        [&]()
        {
            std::string body = "{\"action\":\"sign-in\",\"email\":" + json::quote(email) +
                               ",\"password\":" + json::quote(password) + "}";
            http::Response response = send("POST", "/api/v1/archive-account", body);
            std::fill(body.begin(), body.end(), '\0');
            return response;
        });
}

Result<ArchiveAccount> Client::archive_sign_out()
{
    return archive_reply([this]() { return send("POST", "/api/v1/archive-account", "{\"action\":\"sign-out\"}"); });
}

Result<CatalogueStatus> Client::catalogue_status()
{
    Result<CatalogueStatus> result;
    const http::Response response = send("GET", "/api/v1/catalog/updates");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_catalogue_status(value);
    return result;
}

Result<CatalogueStatus> Client::refresh_catalogue()
{
    Result<CatalogueStatus> result;
    const http::Response response =
        send("POST", "/api/v1/catalog/updates", "{\"action\":\"refresh\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_catalogue_status(value);
    return result;
}

Result<ServiceUpdate> Client::service_update()
{
    Result<ServiceUpdate> result;
    const http::Response response = send("GET", "/api/v1/updates");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_service_update(value);
    return result;
}

Result<GameUpdateStatus> Client::game_updates()
{
    Result<GameUpdateStatus> result;
    const http::Response response = send("GET", "/api/v1/game-updates");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_game_update_status(value);
    return result;
}

Result<GameUpdateStatus> Client::refresh_game_updates()
{
    Result<GameUpdateStatus> result;
    const http::Response response =
        send("POST", "/api/v1/game-updates", "{\"action\":\"refresh\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_game_update_status(value);
    return result;
}

Result<GameUpdateStatus> Client::game_update_job(const std::string &action, const std::string &title_id)
{
    Result<GameUpdateStatus> result;
    const http::Response response =
        send("POST", "/api/v1/game-updates",
             "{\"action\":\"" + action + "\",\"titleId\":\"" + title_id + "\"}");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_game_update_status(value);
    return result;
}

Result<ServiceUpdate> Client::service_action(const UpdateRequest &request)
{
    Result<ServiceUpdate> result;
    const http::Response response = send("POST", "/api/v1/updates", update_body(request));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_service_update(value);
    return result;
}

Result<SavedPayload> Client::saved_payload()
{
    Result<SavedPayload> result;
    constexpr std::size_t kMaxImage = 64u << 20;
    http::Response response = send("GET", "/api/v1/system/payload", {}, kMaxImage);
    if (fail(response, &result))
        return result;
    const std::string &body = response.body;
    // Only an ELF64 little-endian x86-64 file is worth handing to the loader.
    const bool elf = body.size() >= 64 && body.size() <= kMaxImage &&
                     body.compare(0, 6, "\177ELF\2\1") == 0 &&
                     static_cast<unsigned char>(body[18]) == 62 && body[19] == 0;
    if (!elf)
    {
        result.error = tr("The service sent a copy of itself that can’t be started.");
        return result;
    }
    result.value.image = std::move(response.body);
    result.value.version = std::move(response.orbit_version);
    return result;
}

Result<ServiceUpdate> Client::update_all(const ServiceUpdate &service, const TvAppStatus &tv)
{
    std::string body = "{\"action\":\"update-all\"";
    if (service.needs_install())
        body += ",\"serviceVersion\":" + json::quote(service.latest_version) +
                ",\"serviceChecksum\":" + json::quote(service.checksum);
    if (tv.update_available)
        body += ",\"tvAppVersion\":" + json::quote(tv.latest_version) +
                ",\"tvAppChecksum\":" + json::quote(tv.checksum);
    body += "}";
    Result<ServiceUpdate> result;
    const http::Response response = send("POST", "/api/v1/updates", body);
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_service_update(value);
    return result;
}

Result<TvAppStatus> Client::tv_app()
{
    Result<TvAppStatus> result;
    const http::Response response = send("GET", "/api/v1/tv-app");
    if (fail(response, &result))
        return result;
    json::Value value;
    if (!json::parse(response.body, &value) || !value.is_object())
        result.error = tr("The service sent a response that couldn’t be read.");
    else
        result.value = parse_tv_app(value);
    return result;
}

Result<TvAppStatus> Client::tv_app_action(const UpdateRequest &request)
{
    Result<TvAppStatus> result;
    const http::Response response = send("POST", "/api/v1/tv-app", update_body(request));
    if (fail(response, &result))
        return result;
    json::Value value;
    if (json::parse(response.body, &value) && value.is_object())
        result.value = parse_tv_app(value);
    return result;
}

} // namespace orbit::api
