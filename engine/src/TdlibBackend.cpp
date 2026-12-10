/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/ITelegramBackend.hpp"
#include "estagigram/engine/TdlibTranslator.hpp"

#ifdef ESTAGIGRAM_ENABLE_TDLIB
#ifndef TDJSON_STATIC_DEFINE
#define TDJSON_STATIC_DEFINE 1
#endif
#include <td/telegram/td_json_client.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace estagigram::engine {
namespace {

class TdlibBackend final : public ITelegramBackend {
public:
    ~TdlibBackend() override { stop(); }

    bool start(const BackendConfig& cfg, UpdateCallback on_update) override {
        stop();
        {
            std::lock_guard<std::mutex> lock(trans_mutex_);
            cfg_ = cfg;
            on_update_ = std::move(on_update);
            translator_ = TdlibTranslator{};
            translator_.setConfig(cfg_);
        }

        // Mantem logs da TDLib em nivel minimo no console/arquivo
        core::Json log_req = core::Json::object();
        log_req["@type"] = "setLogVerbosityLevel";
        log_req["new_verbosity_level"] = 1;
        td_execute(log_req.dump().c_str());

        client_id_ = td_create_client_id();
        running_.store(true);
        rx_thread_ = std::thread(&TdlibBackend::receiveLoop, this);

        core::Json wake = core::Json::object();
        wake["@type"] = "getOption";
        wake["name"] = "version";
        td_send(client_id_, wake.dump().c_str());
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
            if (rx_thread_.joinable()) {
                rx_thread_.join();
            }
        }
        client_id_ = -1;
    }

    void send(const core::Json& req) override {
        std::string type = req.getString("@type");
        if (type == "configureApiCredentials") {
            bool restart_needed = false;
            BackendConfig next_cfg;
            UpdateCallback cb_copy;
            std::vector<core::Json> out_reqs;
            {
                std::lock_guard<std::mutex> lock(trans_mutex_);
                if (req.contains("api_id")) cfg_.api_id = static_cast<int>(req.getInt("api_id", cfg_.api_id));
                if (req.contains("api_hash")) cfg_.api_hash = req.getString("api_hash", cfg_.api_hash);
                if (req.contains("use_test_dc")) cfg_.use_test_dc = req.getBool("use_test_dc", cfg_.use_test_dc);

                if (translator_.isWaitingTdlibParams()) {
                    out_reqs = translator_.translateOutgoing(req);
                } else {
                    restart_needed = true;
                    next_cfg = cfg_;
                    cb_copy = on_update_;
                }
            }
            if (restart_needed) {
                start(next_cfg, cb_copy);
                return;
            }
            int cid = client_id_;
            if (cid >= 0) {
                for (const auto& r : out_reqs) {
                    td_send(cid, r.dump().c_str());
                }
            }
            return;
        }

        int cid = client_id_;
        if (cid < 0) return;

        std::vector<core::Json> td_reqs;
        {
            std::lock_guard<std::mutex> lock(trans_mutex_);
            td_reqs = translator_.translateOutgoing(req);
        }
        for (const auto& r : td_reqs) {
            td_send(cid, r.dump().c_str());
        }
    }

    void setNetworkType(const std::string& net_type) override {
        int cid = client_id_;
        if (cid < 0) return;
        core::Json req = core::Json::object();
        req["@type"] = "setNetworkType";
        core::Json nt = core::Json::object();
        if (net_type == "offline") nt["@type"] = "networkTypeNone";
        else if (net_type == "cellular") nt["@type"] = "networkTypeMobile";
        else nt["@type"] = "networkTypeWiFi";
        req["type"] = std::move(nt);
        td_send(cid, req.dump().c_str());
    }

private:
    BackendConfig cfg_{};
    UpdateCallback on_update_{};
    TdlibTranslator translator_{};
    std::mutex trans_mutex_{};
    int client_id_{-1};
    std::atomic<bool> running_{false};
    std::thread rx_thread_{};

    void receiveLoop() {
        while (running_.load()) {
            const char* res = td_receive(0.5);
            if (!res) continue;
            auto parsed = core::Json::parse(res);
            if (!parsed || !parsed->isObject()) continue;

            std::vector<core::Json> follow_ups;
            std::vector<core::Json> events;
            UpdateCallback cb_copy;
            {
                std::lock_guard<std::mutex> lock(trans_mutex_);
                events = translator_.translateIncoming(*parsed, follow_ups);
                cb_copy = on_update_;
            }

            int cid = client_id_;
            if (cid >= 0) {
                for (const auto& f : follow_ups) {
                    td_send(cid, f.dump().c_str());
                }
            }
            if (cb_copy) {
                for (const auto& ev : events) {
                    cb_copy(ev);
                }
            }
        }
    }
};

} // namespace

std::unique_ptr<ITelegramBackend> createTdlibBackend() {
    return std::make_unique<TdlibBackend>();
}

} // namespace estagigram::engine
#endif
