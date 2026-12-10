/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/CacheManager.hpp"
#include "estagigram/core/Database.hpp"
#include "estagigram/core/IpcFraming.hpp"
#include "estagigram/core/IpcServer.hpp"
#include "estagigram/core/OutboxManager.hpp"
#include "estagigram/engine/BpsNavigatorQnx.hpp"
#include "estagigram/engine/IHubBackend.hpp"
#include "estagigram/engine/ITelegramBackend.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace estagigram::engine {

struct EngineOptions {
    std::string data_dir{};
    std::string asset_dir{};
    int api_id{0};
    std::string api_hash{};
    bool use_test_dc{false};
    bool api_credentials_embedded{false};
    int requested_ipc_port{0};
    bool enable_hub{true};
};

class EngineApp {
public:
    EngineApp(std::unique_ptr<ITelegramBackend> tg, std::unique_ptr<IHubBackend> hub);
    ~EngineApp();

    bool start(const EngineOptions& opts, std::string* error = nullptr);
    void stop();
    void requestStop();
    bool isRunning() const { return running_.load(); }
    void waitUntilStopped();

    int ipcPort() const { return ipc_.port(); }
    const std::string& ipcToken() const { return token_; }
    const std::string& descriptorPath() const { return descriptor_path_; }

    core::Database& database() { return db_; }
    IHubBackend* hubBackend() { return hub_.get(); }
    ITelegramBackend* telegramBackend() { return tg_.get(); }

    // Para uso em eventos vindos do BPS Navigator (MARKREAD, MARKUNREAD, DELETE, TIMER_FIRED, netstatus)
    void handleInvokeAction(const InvokeActionEvent& ev);
    void handleNetworkChange(const std::string& net_type);
    void drainOutboxOnce();

private:
    EngineOptions opts_{};
    std::unique_ptr<ITelegramBackend> tg_{};
    std::unique_ptr<IHubBackend> hub_{};
    core::Database db_{};
    std::unique_ptr<core::CacheManager> cache_{};
    std::unique_ptr<core::OutboxManager> outbox_{};
    core::IpcServer ipc_{};

    std::string token_{};
    std::string descriptor_path_{};
    std::string api_config_path_{};
    std::string auth_state_{"wait_phone"};
    std::string auth_hint_{};
    std::string network_state_{"ready"};
    core::PowerMode power_mode_{core::PowerMode::Realtime};
    std::atomic<bool> running_{false};
    std::thread worker_thread_{};
    mutable std::mutex state_mutex_{};
    std::int64_t next_local_msg_id_{-1};

    core::Json handleCommand(int client_id, const std::string& method, const core::Json& params);
    void handleBackendUpdate(const core::Json& update);
    void workerLoop();
    void dispatchOutboxItem(const core::OutboxItem& item);
    void syncChatToHub(const core::Chat& chat, bool notify);
    void notifyPowerMode(core::PowerMode mode);
    void loadRuntimeApiCredentials();
    bool saveRuntimeApiCredentials(int api_id, const std::string& api_hash, bool use_test_dc);
    void ensureChatExistsForMessage(std::int64_t chat_id);
};

} // namespace estagigram::engine
