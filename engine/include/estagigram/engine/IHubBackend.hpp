/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Types.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace estagigram::engine {

struct HubNotificationEvent {
    std::int64_t chat_id{0};
    std::string title{};
    std::string preview{};
    std::int64_t timestamp{0};
    int unread_count{0};
};

class IHubBackend {
public:
    virtual ~IHubBackend() = default;

    virtual bool openAndRegisterAccount(const std::string& asset_base_path) = 0;
    virtual void close() = 0;
    virtual bool isAvailable() const = 0;

    virtual bool syncChatItem(const core::Chat& chat, bool is_new) = 0;
    virtual bool removeChatItem(std::int64_t chat_id) = 0;
    virtual bool removeAccount() = 0;

    virtual void postNotification(const HubNotificationEvent& ev) = 0;
};

std::unique_ptr<IHubBackend> createQnxHubBackend();
std::unique_ptr<IHubBackend> createMockHubBackend();

} // namespace estagigram::engine
