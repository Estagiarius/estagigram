/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/ITelegramBackend.hpp"

#ifdef ESTAGIGRAM_ENABLE_TDLIB
#include <td/telegram/td_json_client.h>

#include <atomic>
#include <thread>

namespace estagigram::engine {
namespace {

class TdlibBackend final : public ITelegramBackend {
public:
    ~TdlibBackend() override { stop(); }

    bool start(const BackendConfig& cfg, UpdateCallback on_update) override {
        stop();
        cfg_ = cfg;
        on_update_ = std::move(on_update);
        client_id_ = td_create_client_id();
        running_.store(true);
        rx_thread_ = std::thread(&TdlibBackend::receiveLoop, this);

        // Desabilita logs ruidosos da TDLib em stdout
        core::Json log_req = core::Json::object();
        log_req["@type"] = "setLogVerbosityLevel";
        log_req["new_verbosity_level"] = 1;
        td_execute(log_req.dump().c_str());

        core::Json wake = core::Json::object();
        wake["@type"] = "getOption";
        wake["name"] = "version";
        send(wake);
        return true;
    }

    void stop() override {
        bool expected = true;
        if (running_.compare_exchange_strong(expected, false)) {
            if (client_id_ >= 0) {
                core::Json close_req = core::Json::object();
                close_req["@type"] = "close";
                td_send(client_id_, close_req.dump().c_str());
            }
            if (rx_thread_.joinable()) rx_thread_.join();
        }
        client_id_ = -1;
    }

    void send(const core::Json& td_request) override {
        if (client_id_ < 0) return;
        std::string type = td_request.getString("@type");
        if (type == "setTdlibParameters") {
            core::Json p = core::Json::object();
            p["@type"] = "setTdlibParameters";
            p["use_test_dc"] = cfg_.use_test_dc;
            p["database_directory"] = cfg_.data_dir + "/tdlib_db";
            p["files_directory"] = cfg_.files_dir;
            p["use_file_database"] = true;
            p["use_chat_info_database"] = true;
            p["use_message_database"] = true;
            p["use_secret_chats"] = false;
            p["api_id"] = cfg_.api_id;
            p["api_hash"] = cfg_.api_hash;
            p["system_language_code"] = "pt-BR";
            p["device_model"] = "BlackBerry Q5";
            p["system_version"] = "BlackBerry 10.3.3";
            p["application_version"] = "1.0.0";
            p["enable_storage_optimizer"] = true;
            td_send(client_id_, p.dump().c_str());
            return;
        }
        td_send(client_id_, td_request.dump().c_str());
    }

    void setNetworkType(const std::string& net_type) override {
        if (client_id_ < 0) return;
        core::Json req = core::Json::object();
        req["@type"] = "setNetworkType";
        core::Json nt = core::Json::object();
        if (net_type == "offline") nt["@type"] = "networkTypeNone";
        else if (net_type == "cellular") nt["@type"] = "networkTypeMobile";
        else nt["@type"] = "networkTypeWiFi";
        req["type"] = std::move(nt);
        td_send(client_id_, req.dump().c_str());
    }

private:
    BackendConfig cfg_{};
    UpdateCallback on_update_{};
    int client_id_{-1};
    std::atomic<bool> running_{false};
    std::thread rx_thread_{};

    void receiveLoop() {
        while (running_.load()) {
            const char* res = td_receive(0.5);
            if (!res) continue;
            auto j = core::Json::parse(res);
            if (!j) continue;
            if (j->getString("@type") == "updateAuthorizationState") {
                const auto& st = j->get("authorization_state");
                if (st.getString("@type") == "authorizationStateWaitTdlibParameters") {
                    core::Json init = core::Json::object();
                    init["@type"] = "setTdlibParameters";
                    send(init);
                    continue;
                }
            }
            if (on_update_) on_update_(*j);
        }
    }
};

} // namespace

std::unique_ptr<ITelegramBackend> createTdlibBackend() {
    return std::make_unique<TdlibBackend>();
}

} // namespace estagigram::engine
#endif
