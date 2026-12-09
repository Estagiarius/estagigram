/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/IHubBackend.hpp"

#include <map>
#include <mutex>
#include <vector>

namespace estagigram::engine {

class HubUdsMock final : public IHubBackend {
public:
    bool openAndRegisterAccount(const std::string& asset_base_path) override {
        std::lock_guard<std::mutex> lock(mutex_);
        asset_path_ = asset_base_path;
        account_registered_ = true;
        return true;
    }

    void close() override {
        std::lock_guard<std::mutex> lock(mutex_);
        account_registered_ = false;
    }

    bool isAvailable() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return account_registered_;
    }

    bool syncChatItem(const core::Chat& chat, bool /*is_new*/) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!account_registered_) return false;
        items_[chat.chat_id] = chat;
        return true;
    }

    bool removeChatItem(std::int64_t chat_id) override {
        std::lock_guard<std::mutex> lock(mutex_);
        return items_.erase(chat_id) > 0;
    }

    bool removeAccount() override {
        std::lock_guard<std::mutex> lock(mutex_);
        items_.clear();
        account_registered_ = false;
        return true;
    }

    void postNotification(const HubNotificationEvent& ev) override {
        std::lock_guard<std::mutex> lock(mutex_);
        notifications_.push_back(ev);
    }

private:
    mutable std::mutex mutex_{};
    std::string asset_path_{};
    bool account_registered_{false};
    std::map<std::int64_t, core::Chat> items_{};
    std::vector<HubNotificationEvent> notifications_{};
};

std::unique_ptr<IHubBackend> createMockHubBackend() {
    return std::make_unique<HubUdsMock>();
}

} // namespace estagigram::engine
