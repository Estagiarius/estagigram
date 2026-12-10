/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Json.hpp"
#include "estagigram/engine/ITelegramBackend.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace estagigram::engine {

struct FileTargetRef {
    std::int64_t chat_id{0};
    std::int64_t msg_id{0};
    std::string kind{}; // "thumb" | "media" | "sticker"
};

class TdlibTranslator {
public:
    void setConfig(const BackendConfig& cfg);
    const BackendConfig& config() const { return cfg_; }
    bool hasValidApiCredentials() const;
    bool isWaitingTdlibParams() const { return waiting_tdlib_params_; }

    // Converte comandos internos do EngineApp em requisicoes TDLib JSON v1.8.x
    std::vector<core::Json> translateOutgoing(const core::Json& internal_req);

    // Converte updates/respostas TDLib JSON em eventos normalizados consumidos pelo EngineApp
    std::vector<core::Json> translateIncoming(const core::Json& td_upd,
                                              std::vector<core::Json>& follow_up_requests);

    // Utilitario publico para extrair segundos de espera de mensagens FLOOD_WAIT_X
    static int extractFloodWaitSeconds(const std::string& message);

private:
    struct UserSummary {
        std::int64_t user_id{0};
        std::string full_name{};
        std::string username{};
    };

    struct ChatSummary {
        std::int64_t chat_id{0};
        std::string chat_type{"private"};
        std::string title{};
        std::string username{};
    };

    BackendConfig cfg_{};
    bool waiting_tdlib_params_{false};
    std::map<std::int64_t, UserSummary> users_{};
    std::map<std::int64_t, ChatSummary> chats_{};
    std::map<std::int64_t, std::string> supergroup_usernames_{};
    std::map<std::pair<std::int64_t, std::int64_t>, std::string> pending_msg_uuids_{};
    std::map<std::int64_t, std::vector<FileTargetRef>> file_targets_{};
    std::set<std::int64_t> requested_downloads_{};

    core::Json buildSetTdlibParameters() const;
    core::Json buildFormattedText(const std::string& text_plain, const std::string& entities_json) const;
    core::Json convertTdMessage(const core::Json& td_msg, std::vector<core::Json>& follow_up_requests);
    core::Json convertTdChat(const core::Json& td_chat, std::vector<core::Json>& follow_up_requests);
    void extractMessageContent(const core::Json& content,
                               std::int64_t chat_id,
                               std::int64_t msg_id,
                               core::Json& out_msg,
                               std::vector<core::Json>& follow_up_requests);
    void registerFileTarget(std::int64_t file_id, const FileTargetRef& ref,
                            int auto_download_priority,
                            std::vector<core::Json>& follow_up_requests);
    std::string resolveSenderName(const core::Json& sender_id_obj) const;
    std::int64_t resolveSenderNumericId(const core::Json& sender_id_obj) const;
};

} // namespace estagigram::engine
