// Géode - Finds a Géode server on the local network.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/atlas_discovery.hpp"

#include "orbit/http.hpp"
#include "orbit/json.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace orbit::atlas
{

namespace
{

constexpr int kPorts[] = {80, 8080, 8000, 8888};
// Folders a server is usually installed in (Web Station: the shared "web" folder).
constexpr const char *kFolders[] = {"/geode/", "/geode/server/", "/orbit-atlas/", "/atlas/", "/orbit-atlas/server/", "/"};
constexpr int kBatch = 48;
constexpr int kConnectMs = 350;

struct Pending
{
    int fd = -1;
    unsigned host = 0;
    int port = 0;
};

int start_connect(const char *ip, int port)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        ::close(fd);
        return -1;
    }
    sockaddr_in address;
    std::memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    if (::inet_pton(AF_INET, ip, &address.sin_addr) != 1)
    {
        ::close(fd);
        return -1;
    }
    const int result = ::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address);
    if (result != 0 && errno != EINPROGRESS)
    {
        ::close(fd);
        return -1;
    }
    return fd;
}

// Which of the batch's connections were accepted within kConnectMs.
std::vector<Pending> accepted(std::vector<Pending> batch)
{
    std::vector<pollfd> fds;
    fds.reserve(batch.size());
    for (const Pending &p : batch)
        fds.push_back(pollfd{p.fd, POLLOUT, 0});
    ::poll(fds.data(), static_cast<nfds_t>(fds.size()), kConnectMs);
    std::vector<Pending> open;
    for (std::size_t i = 0; i < batch.size(); ++i)
    {
        if ((fds[i].revents & POLLOUT) != 0)
        {
            int error = 0;
            socklen_t size = sizeof error;
            if (::getsockopt(batch[i].fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0)
                open.push_back(batch[i]);
        }
        ::close(batch[i].fd);
    }
    return open;
}

} // namespace

bool is_ping_reply(const std::string &body)
{
    json::Value value;
    if (!json::parse(body, &value) || !value.is_object())
        return false;
    return value.flag("ok") && value["schema"].as_int() >= 1 && !value.text("name").empty() &&
           !value.text("version").empty();
}

std::string discover(const std::string &local_ip)
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    int end = 0;
    if (std::sscanf(local_ip.c_str(), "%u.%u.%u.%u%n", &a, &b, &c, &d, &end) != 4 ||
        end != static_cast<int>(local_ip.size()) || a > 255 || b > 255 || c > 255 || d > 255)
        return {};
    bool private_net = a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168);
#ifdef ORBIT_ATLAS_TEST_LOOPBACK
    private_net = private_net || a == 127; // tests only: a server on 127.0.0.x
#endif
    if (!private_net)
        return {};

    // 1. Which neighbours have a web port open (all of them in parallel, a batch at a time).
    std::vector<Pending> web;
    std::vector<Pending> batch;
    for (const int port : kPorts)
    {
        for (unsigned host = 1; host <= 254; ++host)
        {
            if (host == d)
                continue;
            char ip[32];
            std::snprintf(ip, sizeof ip, "%u.%u.%u.%u", a, b, c, host);
            const int fd = start_connect(ip, port);
            if (fd < 0)
                continue;
            batch.push_back(Pending{fd, host, port});
            if (static_cast<int>(batch.size()) >= kBatch)
            {
                for (const Pending &p : accepted(std::move(batch)))
                    web.push_back(p);
                batch.clear();
            }
        }
    }
    if (!batch.empty())
        for (const Pending &p : accepted(std::move(batch)))
            web.push_back(p);

    // 2. Ask each one that answered for Géode's ping, in the usual folders.
    for (const Pending &p : web)
    {
        char ip[32];
        std::snprintf(ip, sizeof ip, "%u.%u.%u.%u", a, b, c, p.host);
        for (const char *folder : kFolders)
        {
            http::SocketTransport transport(ip, static_cast<std::uint16_t>(p.port), 2000);
            http::Request request;
            request.path = std::string(folder) + "api.php?r=ping";
            request.max_bytes = 4096;
            const http::Response response = transport.send(request);
            if (response.status == 200 && is_ping_reply(response.body))
            {
                std::string address = std::string("http://") + ip;
                if (p.port != 80)
                    address += ":" + std::to_string(p.port);
                return address + folder + "api.php?r=nas";
            }
        }
    }
    return {};
}

} // namespace orbit::atlas
