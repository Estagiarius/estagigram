/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Types.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace estagigram::core {

class HubMapper {
public:
    static constexpr std::int64_t kHubAccountId = 0x45535447LL; // "ESTG"
    static constexpr const char* kHubMimeType = "application/vnd.estagiarius.estagigram.chat";
    static constexpr const char* kActionQuickReply = "com.estagiarius.estagigram.QUICK_REPLY";
    static constexpr const char* kActionMarkRead = "com.estagiarius.estagigram.MARKREAD";
    static constexpr const char* kActionMarkUnread = "com.estagiarius.estagigram.MARKUNREAD";

    static std::string makeSourceId(std::int64_t chat_id);
    static std::optional<std::int64_t> parseChatIdFromSourceId(const std::string& source_id);
    static std::optional<std::int64_t> parseChatIdFromInvokePayload(const std::string& uri, const std::string& data);

    static unsigned int contextMaskForUnreadCount(int unread_count);
};

} // namespace estagigram::core
