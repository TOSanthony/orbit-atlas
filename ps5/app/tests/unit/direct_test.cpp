// Géode TV app - The app's own answers to the service API (no payload).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/direct.hpp"
#include "orbit/json.hpp"
#include "orbit/model.hpp"
#include "support.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace orbit
{
namespace
{

const char *kIndex = R"({"schemaVersion":1,"releases":[
 {"id":"atlas-a1","title":"007 First Light","titleId":"PPSA11386","gameId":"PPSA11386","platform":"ps5","filename":"x.pkg",
  "url":"http://nas/f/a1.pkg","sizeBytes":50261695271,"format":"FPKG","version":"01.018.000","tagline":"",
  "cover":"http://nas/api.php?r=img&id=PPSA11386&k=icon","hero":"http://nas/api.php?r=img&id=PPSA11386&k=bg",
  "screenshots":["http://nas/s1.jpg"],"videos":["Teaser"],"videoIds":["slAhuh21ii8"],"videoThumbs":["http://nas/v1.jpg"],
  "videoStreams":["http://nas/api.php?r=trailer&v=slAhuh21ii8"]},
 {"id":"atlas-d1","title":"Costume DLC 1","titleId":"PPSA11386","gameId":"PPSA11386","platform":"ps5","filename":"d.pkg",
  "url":"http://nas/f/d1.pkg","sizeBytes":1255292,"tagline":"DLC"}]})";

http::Response reply(int status, std::string body)
{
    http::Response r;
    r.status = status;
    r.body = std::move(body);
    return r;
}

TEST(Direct, ResolvesAddresses)
{
    EXPECT_EQ(direct::Transport::resolve("http://nas/geode/api.php?r=nas", "covers/a.png"), "http://nas/geode/covers/a.png");
    EXPECT_EQ(direct::Transport::resolve("http://nas/geode/api.php?r=nas", "/a.png"), "http://nas/a.png");
    EXPECT_EQ(direct::Transport::resolve("http://nas/x", "https://other/a.png"), "https://other/a.png");
}

TEST(Direct, ListsGamesAndAddonsFromTheIndexWithoutTheService)
{
    char dir_template[] = "/tmp/directXXXXXX";
    ASSERT_NE(mkdtemp(dir_template), nullptr);
    test::ScriptedTransport service;
    service.reply = [](const http::Request &) { http::Response r; r.error = "connection refused"; return r; };
    std::string asked;
    direct::Transport transport(service, nullptr, dir_template, [&](const std::string &url, long, std::size_t, const std::string &) {
        asked += url + "\n";
        if (url.find("r=nas") != std::string::npos)
            return reply(200, kIndex);
        if (url.find("k=icon") != std::string::npos || url.find("k=bg") != std::string::npos)
            return reply(200, std::string("\x89PNG\r\n\x1a\n") + "12345");
        return reply(404, "");
    });

    http::Request set;
    set.method = "POST";
    set.path = "/api/v1/sources";
    set.body = R"({"enabled":["nas"],"acknowledged":true,"noticeVersion":1,"nasUrl":"http://nas/api.php?r=nas"})";
    const http::Response sources = transport.send(set);
    json::Value value;
    ASSERT_TRUE(json::parse(sources.body, &value));
    EXPECT_TRUE(value.flag("nasConfigured"));
    EXPECT_EQ(value["nasCount"].as_int(), 1);

    http::Request list;
    list.path = "/api/v1/catalog";
    ASSERT_TRUE(json::parse(transport.send(list).body, &value));
    const std::vector<Release> games = parse_catalog(value);
    ASSERT_EQ(games.size(), 1u);
    EXPECT_EQ(games[0].game_id, "PPSA11386");
    EXPECT_EQ(games[0].artwork_layout, "wide");
    EXPECT_EQ(games[0].screenshots, 1);
    ASSERT_EQ(games[0].video_ids.size(), 1u);

    list.path = "/api/v1/addons";
    ASSERT_TRUE(json::parse(transport.send(list).body, &value));
    const std::vector<Release> addons = parse_catalog(value);
    ASSERT_EQ(addons.size(), 1u);
    EXPECT_EQ(addons[0].base_game_id, "PPSA11386");
    EXPECT_EQ(addons[0].base_title, "007 First Light");

    http::Request cover;
    cover.path = "/api/v1/art/PPSA11386/cover";
    http::Response picture = transport.send(cover);
    EXPECT_EQ(picture.status, 200);
    EXPECT_EQ(picture.content_type, "image/png");
    // Saved on the disk: asked again, it is not fetched again.
    const std::size_t fetched = asked.size();
    EXPECT_EQ(transport.send(cover).status, 200);
    EXPECT_EQ(asked.size(), fetched);
    // The add-on shares its game's picture.
    cover.path = "/api/v1/art/PPSA11386-PPSA11386-atlas-d1/cover";
    EXPECT_EQ(transport.send(cover).status, 200);
}

TEST(Direct, AnswersEmptyListsWhileTheServiceIsOff)
{
    test::ScriptedTransport service;
    service.reply = [](const http::Request &) { http::Response r; r.error = "connection refused"; return r; };
    char dir_template[] = "/tmp/directXXXXXX";
    ASSERT_NE(mkdtemp(dir_template), nullptr);
    direct::Transport transport(service, nullptr, dir_template, [](const std::string &, long, std::size_t, const std::string &) { return reply(404, ""); });
    http::Request request;
    request.path = "/api/v1/downloads";
    EXPECT_EQ(transport.send(request).body, "[]");
    request.path = "/api/v1/system";
    json::Value value;
    ASSERT_TRUE(json::parse(transport.send(request).body, &value));
    EXPECT_TRUE(value.text("version").empty());
}

} // namespace
} // namespace orbit
