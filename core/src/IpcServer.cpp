/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/IpcServer.hpp"
#include "estagigram/core/IpcFraming.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace estagigram::core {
namespace {

std::int64_t steadyNowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

bool setNonBlocking(int fd) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool constantTimeEqual(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

} // namespace

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start(const std::string& token, CommandHandler handler, int requested_port) {
    stop();
    expected_token_ = token;
    handler_ = std::move(handler);

    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    setNonBlocking(fd);

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<std::uint16_t>(requested_port));

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return false;
    }
    socklen_t alen = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
        ::close(fd);
        return false;
    }
    port_ = ntohs(addr.sin_port);

    if (::listen(fd, 16) != 0) {
        ::close(fd);
        return false;
    }

    listen_fd_ = fd;
    running_.store(true);
    accept_thread_ = std::thread(&IpcServer::loop, this);
    return true;
}

void IpcServer::stop() {
    bool expected = true;
    if (running_.compare_exchange_strong(expected, false)) {
        if (listen_fd_ >= 0) {
            ::shutdown(listen_fd_, SHUT_RDWR);
            ::close(listen_fd_);
            listen_fd_ = -1;
        }
        if (accept_thread_.joinable()) {
            accept_thread_.join();
        }
    } else if (listen_fd_ >= 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
    }

    std::lock_guard<std::mutex> lock(clients_mutex_);
    for (auto& kv : clients_) {
        if (kv.second.fd >= 0) ::close(kv.second.fd);
    }
    clients_.clear();
}

int IpcServer::authenticatedClientCount() const {
    std::lock_guard<std::mutex> lock(clients_mutex_);
    int cnt = 0;
    for (const auto& kv : clients_) {
        if (kv.second.authenticated) ++cnt;
    }
    return cnt;
}

void IpcServer::broadcastEvent(const std::string& event_name, const Json& payload) {
    Json env = Json::object();
    env["type"] = "event";
    env["event"] = event_name;
    env["payload"] = payload;
    std::string wire = env.dump();

    std::vector<int> targets;
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        for (const auto& kv : clients_) {
            if (kv.second.authenticated) {
                targets.push_back(kv.second.fd);
            }
        }
    }
    for (int fd : targets) {
        if (!IpcFraming::sendFrameFd(fd, wire)) {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            removeClientLocked(fd);
        }
    }
}

bool IpcServer::sendResponseToClient(int client_id, const Json& response_envelope) {
    std::lock_guard<std::mutex> lock(clients_mutex_);
    auto it = clients_.find(client_id);
    if (it == clients_.end() || !it->second.authenticated) return false;
    return IpcFraming::sendFrameFd(it->second.fd, response_envelope.dump());
}

void IpcServer::removeClientLocked(int fd) {
    auto it = clients_.find(fd);
    if (it != clients_.end()) {
        if (it->second.fd >= 0) ::close(it->second.fd);
        clients_.erase(it);
    }
}

void IpcServer::loop() {
    while (running_.load()) {
        std::vector<struct pollfd> pfds;
        {
            struct pollfd lfd {};
            lfd.fd = listen_fd_;
            lfd.events = POLLIN;
            pfds.push_back(lfd);

            std::lock_guard<std::mutex> lock(clients_mutex_);
            std::int64_t now = steadyNowMs();
            std::vector<int> expired;
            for (const auto& kv : clients_) {
                if (!kv.second.authenticated && (now - kv.second.connected_at_ms > 2000)) {
                    expired.push_back(kv.first);
                    continue;
                }
                struct pollfd cfd {};
                cfd.fd = kv.first;
                cfd.events = POLLIN;
                pfds.push_back(cfd);
            }
            for (int efd : expired) {
                removeClientLocked(efd);
            }
        }

        if (pfds.empty() || pfds[0].fd < 0) break;
        int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 100);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (rc == 0) continue;

        if (pfds[0].revents & POLLIN) {
            while (running_.load()) {
                sockaddr_in caddr {};
                socklen_t clen = sizeof(caddr);
                int cfd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&caddr), &clen);
                if (cfd < 0) break;
                setNonBlocking(cfd);
                std::lock_guard<std::mutex> lock(clients_mutex_);
                ClientConn cc;
                cc.fd = cfd;
                cc.connected_at_ms = steadyNowMs();
                clients_[cfd] = std::move(cc);
            }
        }

        for (std::size_t i = 1; i < pfds.size(); ++i) {
            if (pfds[i].revents & (POLLIN | POLLERR | POLLHUP)) {
                handleReadable(pfds[i].fd);
            }
        }
    }
}

void IpcServer::handleReadable(int fd) {
    std::vector<std::string> frames;
    bool disconnect = false;
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        auto it = clients_.find(fd);
        if (it == clients_.end()) return;
        char buf[4096];
        while (true) {
            ssize_t r = ::recv(fd, buf, sizeof(buf), 0);
            if (r > 0) {
                it->second.recv_buf.append(buf, static_cast<std::size_t>(r));
                if (it->second.recv_buf.size() > IpcFraming::kMaxFrameBytes + 4) {
                    disconnect = true;
                    break;
                }
            } else if (r == 0) {
                disconnect = true;
                break;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                if (errno == EINTR) continue;
                disconnect = true;
                break;
            }
        }
        if (!disconnect) {
            bool proto_err = false;
            std::string payload;
            while (IpcFraming::tryPopFrame(it->second.recv_buf, payload, &proto_err)) {
                frames.push_back(std::move(payload));
            }
            if (proto_err) disconnect = true;
        }
        if (disconnect) {
            removeClientLocked(fd);
            return;
        }
    }

    for (const auto& payload : frames) {
        auto parsed = Json::parse(payload);
        if (!parsed || !parsed->isObject()) {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            removeClientLocked(fd);
            break;
        }
        std::string req_id = parsed->getString("id");
        std::string method = parsed->getString("method");
        const Json& params = parsed->get("params");

        bool need_auth = false;
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            auto it = clients_.find(fd);
            if (it == clients_.end()) break;
            if (!it->second.authenticated) {
                need_auth = true;
                handleClientJson(it->second, payload);
            }
        }
        if (need_auth) {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            if (clients_.find(fd) == clients_.end()) break;
            continue;
        }

        Json resp = Json::object();
        resp["id"] = req_id;
        resp["type"] = "response";
        if (!handler_) {
            resp["ok"] = false;
            Json e = Json::object();
            e["code"] = "NO_HANDLER";
            e["message"] = "Nenhum handler registrado.";
            resp["error"] = std::move(e);
        } else {
            Json out = handler_(fd, method, params);
            if (out.isObject() && out.contains("error") && !out.get("error").isNull()) {
                resp["ok"] = false;
                resp["error"] = out.get("error");
            } else {
                resp["ok"] = true;
                resp["result"] = std::move(out);
            }
        }
        sendResponseToClient(fd, resp);
    }
}

void IpcServer::handleClientJson(ClientConn& conn, const std::string& text) {
    auto parsed = Json::parse(text);
    if (!parsed || !parsed->isObject()) {
        removeClientLocked(conn.fd);
        return;
    }

    std::string req_id = parsed->getString("id");
    std::string method = parsed->getString("method");
    const Json& params = parsed->get("params");

    if (!conn.authenticated) {
        if (method != "auth.hello" || !constantTimeEqual(params.getString("token"), expected_token_)) {
            Json err = Json::object();
            err["id"] = req_id;
            err["type"] = "response";
            err["ok"] = false;
            Json e = Json::object();
            e["code"] = "UNAUTHORIZED";
            e["message"] = "Token IPC invalido ou ausente.";
            err["error"] = std::move(e);
            IpcFraming::sendFrameFd(conn.fd, err.dump());
            removeClientLocked(conn.fd);
            return;
        }
        conn.authenticated = true;
        conn.role = params.getString("role", "ui");

        Json resp = Json::object();
        resp["id"] = req_id;
        resp["type"] = "response";
        resp["ok"] = true;
        Json r = Json::object();
        r["protocol_version"] = 1;
        r["role"] = conn.role;
        resp["result"] = std::move(r);
        IpcFraming::sendFrameFd(conn.fd, resp.dump());
        return;
    }

    Json resp = Json::object();
    resp["id"] = req_id;
    resp["type"] = "response";
    if (!handler_) {
        resp["ok"] = false;
        Json e = Json::object();
        e["code"] = "NO_HANDLER";
        e["message"] = "Nenhum handler registrado.";
        resp["error"] = std::move(e);
    } else {
        Json out = handler_(conn.fd, method, params);
        if (out.isObject() && out.contains("error") && !out.get("error").isNull()) {
            resp["ok"] = false;
            resp["error"] = out.get("error");
        } else {
            resp["ok"] = true;
            resp["result"] = std::move(out);
        }
    }
    IpcFraming::sendFrameFd(conn.fd, resp.dump());
}

} // namespace estagigram::core
