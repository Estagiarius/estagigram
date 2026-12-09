/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Json.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace estagigram::core {

struct EngineDescriptor {
    int pid{0};
    std::string host{"127.0.0.1"};
    int port{0};
    int protocol_version{1};
    std::string token{};
};

class IpcFraming {
public:
    static constexpr std::uint32_t kMaxFrameBytes = 4U * 1024U * 1024U; // 4 MiB

    static std::string encodeFrame(const std::string& payload);
    static bool tryPopFrame(std::string& buffer, std::string& out_payload, bool* protocol_error = nullptr);

    static bool sendFrameFd(int fd, const std::string& payload);
    static bool recvFrameFd(int fd, std::string& out_payload, int timeout_ms = -1);

    static std::string generateHexToken(std::size_t num_bytes = 32);
    static bool writeEngineDescriptorAtomic(const std::string& path, const EngineDescriptor& desc);
    static std::optional<EngineDescriptor> readEngineDescriptor(const std::string& path);
};

} // namespace estagigram::core
