/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/IpcClientSync.hpp"
#include "estagigram/core/IpcFraming.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace estagigram::core {

IpcClientSync::~IpcClientSync() {
    disconnect();
}

bool IpcClientSync::connectAndAuth(const std::string& host, int port, const std::string& token, const std::string& role) {
    disconnect();
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        ::close(fd);
        return false;
    }
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return false;
    }
    fd_ = fd;
    Json p = Json::object();
    p["token"] = token;
    p["role"] = role;
    auto resp = call("auth.hello", p, 2000);
    if (!resp || !resp->getBool("ok", false)) {
        disconnect();
        return false;
    }
    return true;
}

void IpcClientSync::disconnect() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

std::optional<Json> IpcClientSync::call(const std::string& method, const Json& params, int timeout_ms) {
    if (fd_ < 0) return std::nullopt;
    std::string id = "sync-" + std::to_string(next_id_++);
    Json req = Json::object();
    req["id"] = id;
    req["type"] = "command";
    req["method"] = method;
    req["params"] = params;

    if (!IpcFraming::sendFrameFd(fd_, req.dump())) {
        disconnect();
        return std::nullopt;
    }

    for (int i = 0; i < 64; ++i) {
        std::string payload;
        if (!IpcFraming::recvFrameFd(fd_, payload, timeout_ms)) {
            return std::nullopt;
        }
        auto j = Json::parse(payload);
        if (!j || !j->isObject()) return std::nullopt;
        if (j->getString("type") == "event") {
            events_.push_back(std::move(*j));
            continue;
        }
        if (j->getString("id") == id) {
            return j;
        }
    }
    return std::nullopt;
}

std::optional<Json> IpcClientSync::readNextEvent(int timeout_ms) {
    if (!events_.empty()) {
        Json first = std::move(events_.front());
        events_.erase(events_.begin());
        return first;
    }
    if (fd_ < 0) return std::nullopt;
    std::string payload;
    if (!IpcFraming::recvFrameFd(fd_, payload, timeout_ms)) return std::nullopt;
    return Json::parse(payload);
}

} // namespace estagigram::core
