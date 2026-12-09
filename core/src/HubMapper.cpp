/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/Json.hpp"

#include <cstdlib>

namespace estagigram::core {

std::string HubMapper::makeSourceId(std::int64_t chat_id) {
    return "estg_chat_" + std::to_string(chat_id);
}

std::optional<std::int64_t> HubMapper::parseChatIdFromSourceId(const std::string& source_id) {
    static constexpr const char kPrefix[] = "estg_chat_";
    if (source_id.rfind(kPrefix, 0) != 0) return std::nullopt;
    std::string rest = source_id.substr(sizeof(kPrefix) - 1);
    if (rest.empty()) return std::nullopt;
    char* endp = nullptr;
    long long v = std::strtoll(rest.c_str(), &endp, 10);
    if (endp != rest.c_str() + rest.size()) return std::nullopt;
    return static_cast<std::int64_t>(v);
}

std::optional<std::int64_t> HubMapper::parseChatIdFromInvokePayload(const std::string& uri, const std::string& data) {
    auto j = Json::parse(data);
    if (j && j->isObject()) {
        if (j->contains("chat_id")) return j->getInt("chat_id");
        std::string src = j->getString("sourceId");
        if (src.empty()) src = j->getString("syncId");
        if (!src.empty()) {
            auto cid = parseChatIdFromSourceId(src);
            if (cid) return cid;
        }
        const Json& attrs = j->get("attributes");
        if (attrs.isObject()) {
            src = attrs.getString("sourceId");
            if (src.empty()) src = attrs.getString("syncId");
            if (!src.empty()) {
                auto cid = parseChatIdFromSourceId(src);
                if (cid) return cid;
            }
        }
    }
    // Fallback: verificar se URI carrega estg_chat_<id> ou chat_id=<id>
    std::size_t pos = uri.find("estg_chat_");
    if (pos != std::string::npos) {
        std::size_t end = uri.find_first_of("&?#/", pos);
        std::string slice = (end == std::string::npos) ? uri.substr(pos) : uri.substr(pos, end - pos);
        return parseChatIdFromSourceId(slice);
    }
    std::size_t qpos = uri.find("chat_id=");
    if (qpos != std::string::npos) {
        std::string rest = uri.substr(qpos + 8);
        std::size_t end = rest.find_first_of("&?#/");
        if (end != std::string::npos) rest = rest.substr(0, end);
        if (!rest.empty()) {
            char* endp = nullptr;
            long long v = std::strtoll(rest.c_str(), &endp, 10);
            if (endp == rest.c_str() + rest.size()) {
                return static_cast<std::int64_t>(v);
            }
        }
    }
    return std::nullopt;
}

unsigned int HubMapper::contextMaskForUnreadCount(int unread_count) {
    // Bit 1 = pode marcar como lido (tem nao lidas)
    // Bit 2 = pode marcar como nao lido (esta lido)
    return (unread_count > 0) ? 1U : 2U;
}

} // namespace estagigram::core
