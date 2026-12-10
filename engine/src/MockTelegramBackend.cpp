/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/ITelegramBackend.hpp"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace estagigram::engine {
namespace {

class MockTelegramBackend final : public ITelegramBackend {
public:
    bool start(const BackendConfig& cfg, UpdateCallback on_update) override {
        std::lock_guard<std::mutex> lock(mutex_);
        cfg_ = cfg;
        on_update_ = std::move(on_update);
        running_ = true;
        if (cfg_.api_id <= 0 || cfg_.api_hash.empty()) {
            emitAuthState("wait_api_credentials", "");
        } else {
            emitAuthState("wait_phone", "");
        }
        return true;
    }

    void stop() override {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = false;
    }

    void setNetworkType(const std::string& net_type) override {
        std::lock_guard<std::mutex> lock(mutex_);
        network_online_ = (net_type != "offline");
        core::Json u = core::Json::object();
        u["@type"] = "updateConnectionState";
        u["state"] = network_online_ ? "ready" : "waiting_for_network";
        emit(u);
    }

    void send(const core::Json& req) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) return;

        std::string type = req.getString("@type");
        if (type == "configureApiCredentials") {
            cfg_.api_id = static_cast<int>(req.getInt("api_id", 0));
            cfg_.api_hash = req.getString("api_hash");
            cfg_.use_test_dc = req.getBool("use_test_dc", cfg_.use_test_dc);
            if (!logged_in_) {
                if (cfg_.api_id > 0 && !cfg_.api_hash.empty()) {
                    emitAuthState("wait_phone", "");
                } else {
                    emitAuthState("wait_api_credentials", "");
                }
            }
            return;
        }
        if (type == "setAuthenticationPhoneNumber") {
            phone_ = req.getString("phone_number");
            if (phone_ == "+000invalid") {
                core::Json err = core::Json::object();
                err["@type"] = "error";
                err["code"] = 400;
                err["message"] = "API_ID_INVALID";
                err["@extra"] = "auth:set_phone";
                emit(err);
                return;
            }
            emitAuthState("wait_code", "");
            return;
        }
        if (type == "checkAuthenticationCode") {
            std::string code = req.getString("code");
            if (code == "00000") {
                core::Json err = core::Json::object();
                err["@type"] = "error";
                err["code"] = 400;
                err["message"] = "PHONE_CODE_INVALID";
                err["@extra"] = req.contains("@extra") ? req.get("@extra") : core::Json("auth:check_code");
                emit(err);
                return;
            }
            if (phone_.find("9999") != std::string::npos) {
                emitAuthState("wait_password", "Dica: estagigram2fa");
            } else {
                completeLogin();
            }
            return;
        }
        if (type == "checkAuthenticationPassword") {
            std::string pwd = req.getString("password");
            if (pwd == "wrong") {
                core::Json err = core::Json::object();
                err["@type"] = "error";
                err["code"] = 400;
                err["message"] = "PASSWORD_HASH_INVALID";
                err["@extra"] = req.contains("@extra") ? req.get("@extra") : core::Json("auth:check_password");
                emit(err);
                return;
            }
            completeLogin();
            return;
        }
        if (type == "logOut") {
            logged_in_ = false;
            emitAuthState("closed", "");
            return;
        }
        if (type == "testSimulateIncoming") {
            core::Json u = core::Json::object();
            u["@type"] = "updateNewMessage";
            u["chat_id"] = req.getInt("chat_id", 1001);
            u["msg_id"] = next_msg_id_++;
            u["sender_id"] = req.getInt("sender_id", 501);
            u["sender_name"] = req.getString("sender_name", "Ana Clara");
            u["is_outgoing"] = false;
            u["content_type"] = req.getString("content_type", "text");
            u["text_plain"] = req.getString("text", "Mensagem recebida em tempo real");
            u["created_at"] = static_cast<std::int64_t>(std::time(nullptr));
            emit(u);
            return;
        }
        if (type == "testInjectFloodWait") {
            inject_flood_wait_sec_ = static_cast<int>(req.getInt("seconds", 2));
            return;
        }
        if (!network_online_) {
            core::Json err = core::Json::object();
            err["@type"] = "error";
            err["code"] = 503;
            err["message"] = "NETWORK_OFFLINE";
            err["@extra"] = req.get("@extra");
            emit(err);
            return;
        }
        if (type == "sendMessage") {
            if (inject_flood_wait_sec_ > 0) {
                int wait = inject_flood_wait_sec_;
                inject_flood_wait_sec_ = 0;
                core::Json err = core::Json::object();
                err["@type"] = "error";
                err["code"] = 420;
                err["message"] = "FLOOD_WAIT_" + std::to_string(wait);
                err["retry_after_sec"] = wait;
                err["@extra"] = req.get("@extra");
                emit(err);
                return;
            }
            std::int64_t chat_id = req.getInt("chat_id");
            std::int64_t server_id = next_msg_id_++;
            core::Json ok = core::Json::object();
            ok["@type"] = "updateMessageSendSucceeded";
            ok["chat_id"] = chat_id;
            ok["client_uuid"] = req.getString("client_uuid");
            ok["msg_id"] = server_id;
            ok["send_state"] = "sent";
            ok["@extra"] = req.get("@extra");
            emit(ok);

            // Simula leitura do destinatario para chat privado 1001
            if (chat_id == 1001) {
                core::Json rd = core::Json::object();
                rd["@type"] = "updateChatReadOutbox";
                rd["chat_id"] = chat_id;
                rd["last_read_outbox_message_id"] = server_id;
                emit(rd);
            }
            return;
        }
        if (type == "editMessageText") {
            core::Json u = core::Json::object();
            u["@type"] = "updateMessageContent";
            u["chat_id"] = req.getInt("chat_id");
            u["msg_id"] = req.getInt("msg_id");
            u["text_plain"] = req.getString("text_plain");
            u["entities_json"] = req.getString("entities_json", "[]");
            u["edited_at"] = static_cast<std::int64_t>(std::time(nullptr));
            emit(u);
            return;
        }
        if (type == "deleteMessages") {
            core::Json u = core::Json::object();
            u["@type"] = "updateDeleteMessages";
            u["chat_id"] = req.getInt("chat_id");
            u["msg_ids"] = req.get("msg_ids");
            emit(u);
            return;
        }
        if (type == "searchPublicChats") {
            std::string q = req.getString("query");
            core::Json res = core::Json::object();
            res["@type"] = "chats";
            res["@extra"] = req.get("@extra");
            core::Json arr = core::Json::array();
            if (!q.empty()) {
                core::Json ch = core::Json::object();
                ch["chat_id"] = static_cast<std::int64_t>(9001);
                ch["chat_type"] = "channel";
                ch["title"] = "Canal BB10 Dev (" + q + ")";
                ch["username"] = "bb10dev";
                arr.pushBack(std::move(ch));
            }
            res["items"] = std::move(arr);
            emit(res);
            return;
        }
        if (type == "downloadFile") {
            std::int64_t fid = req.getInt("file_id");
            if (fid > 0) {
                core::Json ev = core::Json::object();
                ev["@type"] = "updateFileReady";
                ev["file_id"] = fid;
                ev["local_path"] = cfg_.files_dir + "/file_" + std::to_string(fid) + ".jpg";
                ev["size_bytes"] = static_cast<std::int64_t>(2048);
                ev["targets"] = core::Json::array();
                emit(ev);
            }
            return;
        }
        if (type == "testProxy") {
            core::Json res = core::Json::object();
            res["@type"] = "seconds";
            res["seconds"] = 0.042;
            res["@extra"] = req.get("@extra");
            emit(res);
            return;
        }
    }

private:
    BackendConfig cfg_{};
    UpdateCallback on_update_{};
    std::mutex mutex_{};
    bool running_{false};
    bool logged_in_{false};
    bool network_online_{true};
    std::string phone_{};
    std::int64_t next_msg_id_{2000};
    int inject_flood_wait_sec_{0};

    void emit(const core::Json& u) {
        if (on_update_) on_update_(u);
    }

    void emitAuthState(const std::string& state, const std::string& hint) {
        core::Json u = core::Json::object();
        u["@type"] = "updateAuthorizationState";
        u["state"] = state;
        if (!hint.empty()) u["hint"] = hint;
        emit(u);
    }

    void completeLogin() {
        logged_in_ = true;
        emitAuthState("ready", "");
        seedInitialData();
    }

    void seedInitialData() {
        std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));

        auto pushFolder = [&](std::int64_t id, const std::string& title, int sort_idx, std::vector<std::int64_t> cids) {
            core::Json u = core::Json::object();
            u["@type"] = "updateChatFolders";
            u["folder_id"] = id;
            u["title"] = title;
            u["sort_index"] = sort_idx;
            core::Json arr = core::Json::array();
            for (std::int64_t cid : cids) arr.pushBack(cid);
            u["chat_ids"] = std::move(arr);
            emit(u);
        };
        pushFolder(1, "Trabalho", 1, {1001, 1002});
        pushFolder(2, "Noticias", 2, {1003});

        auto pushChat = [&](std::int64_t id, const std::string& type, const std::string& title,
                            bool pinned, bool muted, int unread, const std::string& preview, std::int64_t order) {
            core::Json u = core::Json::object();
            u["@type"] = "updateNewChat";
            u["chat_id"] = id;
            u["chat_type"] = type;
            u["title"] = title;
            u["is_pinned"] = pinned;
            u["is_muted"] = muted;
            u["unread_count"] = unread;
            u["last_msg_id"] = 100 + id;
            u["last_msg_preview"] = preview;
            u["last_msg_date"] = now - (1003 - id) * 60;
            u["sort_order"] = order;
            emit(u);
        };

        pushChat(1001, "private", "Ana Clara", true, false, 1, "Bem-vinda ao Estagigram no Q5!", 9000);
        pushChat(1002, "supergroup", "BlackBerry 10 Brasil", false, true, 0, "Build armle-v7 rodando liso", 8000);
        pushChat(1003, "channel", "Canal Estagigram", false, false, 2, "Lancamento v1.0 em breve", 7000);

        core::Json msg = core::Json::object();
        msg["@type"] = "updateNewMessage";
        msg["chat_id"] = static_cast<std::int64_t>(1001);
        msg["msg_id"] = static_cast<std::int64_t>(1101);
        msg["sender_id"] = static_cast<std::int64_t>(501);
        msg["sender_name"] = "Ana Clara";
        msg["is_outgoing"] = false;
        msg["content_type"] = "text";
        msg["text_plain"] = "Bem-vinda ao Estagigram no Q5!";
        msg["created_at"] = now - 120;
        emit(msg);
    }
};

} // namespace

std::unique_ptr<ITelegramBackend> createMockTelegramBackend() {
    return std::make_unique<MockTelegramBackend>();
}

} // namespace estagigram::engine
