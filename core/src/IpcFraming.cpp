/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/IpcFraming.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace estagigram::core {

std::string IpcFraming::encodeFrame(const std::string& payload) {
    std::uint32_t n = static_cast<std::uint32_t>(payload.size());
    std::string frame;
    frame.resize(4 + payload.size());
    frame[0] = static_cast<char>((n >> 24) & 0xFF);
    frame[1] = static_cast<char>((n >> 16) & 0xFF);
    frame[2] = static_cast<char>((n >> 8) & 0xFF);
    frame[3] = static_cast<char>(n & 0xFF);
    if (!payload.empty()) {
        std::memcpy(frame.data() + 4, payload.data(), payload.size());
    }
    return frame;
}

bool IpcFraming::tryPopFrame(std::string& buffer, std::string& out_payload, bool* protocol_error) {
    if (protocol_error) *protocol_error = false;
    if (buffer.size() < 4) return false;
    const unsigned char* hdr = reinterpret_cast<const unsigned char*>(buffer.data());
    std::uint32_t len = (static_cast<std::uint32_t>(hdr[0]) << 24) |
                        (static_cast<std::uint32_t>(hdr[1]) << 16) |
                        (static_cast<std::uint32_t>(hdr[2]) << 8) |
                        static_cast<std::uint32_t>(hdr[3]);
    if (len == 0 || len > kMaxFrameBytes) {
        if (protocol_error) *protocol_error = true;
        return false;
    }
    if (buffer.size() < 4 + len) return false;
    out_payload.assign(buffer.data() + 4, len);
    buffer.erase(0, 4 + len);
    return true;
}

bool IpcFraming::sendFrameFd(int fd, const std::string& payload) {
    if (payload.empty() || payload.size() > kMaxFrameBytes) return false;
    std::string frame = encodeFrame(payload);
    std::size_t sent = 0;
    while (sent < frame.size()) {
        ssize_t w = ::send(fd, frame.data() + sent, frame.size() - sent, 0);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        sent += static_cast<std::size_t>(w);
    }
    return true;
}

namespace {
bool readExactFd(int fd, char* dst, std::size_t len, int timeout_ms) {
    std::size_t got = 0;
    while (got < len) {
        if (timeout_ms >= 0) {
            struct pollfd pfd {};
            pfd.fd = fd;
            pfd.events = POLLIN;
            int rc = ::poll(&pfd, 1, timeout_ms);
            if (rc <= 0) return false;
        }
        ssize_t r = ::recv(fd, dst + got, len - got, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (r == 0) return false;
        got += static_cast<std::size_t>(r);
    }
    return true;
}
} // namespace

bool IpcFraming::recvFrameFd(int fd, std::string& out_payload, int timeout_ms) {
    unsigned char hdr[4];
    if (!readExactFd(fd, reinterpret_cast<char*>(hdr), 4, timeout_ms)) return false;
    std::uint32_t len = (static_cast<std::uint32_t>(hdr[0]) << 24) |
                        (static_cast<std::uint32_t>(hdr[1]) << 16) |
                        (static_cast<std::uint32_t>(hdr[2]) << 8) |
                        static_cast<std::uint32_t>(hdr[3]);
    if (len == 0 || len > kMaxFrameBytes) return false;
    out_payload.resize(len);
    return readExactFd(fd, out_payload.data(), len, timeout_ms);
}

std::string IpcFraming::generateHexToken(std::size_t num_bytes) {
    std::vector<unsigned char> buf(num_bytes);
    bool read_ok = false;
    int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        std::size_t got = 0;
        while (got < num_bytes) {
            ssize_t r = ::read(fd, buf.data() + got, num_bytes - got);
            if (r <= 0) break;
            got += static_cast<std::size_t>(r);
        }
        ::close(fd);
        read_ok = (got == num_bytes);
    }
    if (!read_ok) {
        std::random_device rd;
        for (std::size_t i = 0; i < num_bytes; ++i) {
            buf[i] = static_cast<unsigned char>(rd() & 0xFF);
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(num_bytes * 2);
    for (unsigned char b : buf) {
        hex.push_back(kHex[(b >> 4) & 0xF]);
        hex.push_back(kHex[b & 0xF]);
    }
    return hex;
}

bool IpcFraming::writeEngineDescriptorAtomic(const std::string& path, const EngineDescriptor& desc) {
    Json obj = Json::object();
    obj["pid"] = desc.pid;
    obj["host"] = desc.host;
    obj["port"] = desc.port;
    obj["protocol_version"] = desc.protocol_version;
    obj["token"] = desc.token;
    std::string content = obj.dump(2) + "\n";

    std::string tmp = path + ".tmp." + std::to_string(::getpid());
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return false;
    std::size_t off = 0;
    while (off < content.size()) {
        ssize_t w = ::write(fd, content.data() + off, content.size() - off);
        if (w <= 0) {
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        off += static_cast<std::size_t>(w);
    }
    ::fchmod(fd, 0600);
    ::fsync(fd);
    ::close(fd);
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

std::optional<EngineDescriptor> IpcFraming::readEngineDescriptor(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return std::nullopt;
    std::string content;
    char buf[1024];
    ssize_t r = 0;
    while ((r = ::read(fd, buf, sizeof(buf))) > 0) {
        content.append(buf, static_cast<std::size_t>(r));
        if (content.size() > 65536) break;
    }
    ::close(fd);
    auto j = Json::parse(content);
    if (!j || !j->isObject()) return std::nullopt;
    EngineDescriptor d;
    d.pid = static_cast<int>(j->getInt("pid", 0));
    d.host = j->getString("host", "127.0.0.1");
    d.port = static_cast<int>(j->getInt("port", 0));
    d.protocol_version = static_cast<int>(j->getInt("protocol_version", 1));
    d.token = j->getString("token");
    if (d.port <= 0 || d.token.empty()) return std::nullopt;
    return d;
}

} // namespace estagigram::core
