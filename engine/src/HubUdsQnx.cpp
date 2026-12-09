/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/IHubBackend.hpp"
#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/Json.hpp"

#ifdef __QNXNTO__

#include <bb/pim/unified/unified_data_source.h>
#include <bps/notification.h>

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#include <string>

namespace estagigram::engine {
namespace {

struct UdsApi {
    void* lib{nullptr};

#define ESTG_UDS_FN(name) decltype(&uds_##name) name{nullptr}
    ESTG_UDS_FN(init);
    ESTG_UDS_FN(close);
    ESTG_UDS_FN(register_client);
    ESTG_UDS_FN(unregister_client);
    ESTG_UDS_FN(get_service_status);
    ESTG_UDS_FN(account_data_create);
    ESTG_UDS_FN(account_data_destroy);
    ESTG_UDS_FN(account_data_set_id);
    ESTG_UDS_FN(account_data_set_name);
    ESTG_UDS_FN(account_data_set_description);
    ESTG_UDS_FN(account_data_set_icon);
    ESTG_UDS_FN(account_data_set_locked_icon);
    ESTG_UDS_FN(account_data_set_supports_compose);
    ESTG_UDS_FN(account_data_set_target_name);
    ESTG_UDS_FN(account_data_set_type);
    ESTG_UDS_FN(account_added);
    ESTG_UDS_FN(account_updated);
    ESTG_UDS_FN(account_removed);
    ESTG_UDS_FN(item_action_data_create);
    ESTG_UDS_FN(item_action_data_destroy);
    ESTG_UDS_FN(item_action_data_set_action);
    ESTG_UDS_FN(item_action_data_set_target);
    ESTG_UDS_FN(item_action_data_set_type);
    ESTG_UDS_FN(item_action_data_set_title);
    ESTG_UDS_FN(item_action_data_set_image_source);
    ESTG_UDS_FN(item_action_data_set_mime_type);
    ESTG_UDS_FN(item_action_data_set_placement);
    ESTG_UDS_FN(item_action_data_set_context_mask);
    ESTG_UDS_FN(register_item_context_action);
    ESTG_UDS_FN(inbox_item_data_create);
    ESTG_UDS_FN(inbox_item_data_destroy);
    ESTG_UDS_FN(inbox_item_data_set_account_id);
    ESTG_UDS_FN(inbox_item_data_set_source_id);
    ESTG_UDS_FN(inbox_item_data_set_sync_id);
    ESTG_UDS_FN(inbox_item_data_set_name);
    ESTG_UDS_FN(inbox_item_data_set_description);
    ESTG_UDS_FN(inbox_item_data_set_icon);
    ESTG_UDS_FN(inbox_item_data_set_mime_type);
    ESTG_UDS_FN(inbox_item_data_set_user_data);
    ESTG_UDS_FN(inbox_item_data_set_timestamp);
    ESTG_UDS_FN(inbox_item_data_set_unread_count);
    ESTG_UDS_FN(inbox_item_data_set_total_count);
    ESTG_UDS_FN(inbox_item_data_set_context_state);
    ESTG_UDS_FN(inbox_item_data_set_notification_state);
    ESTG_UDS_FN(item_added);
    ESTG_UDS_FN(item_updated);
    ESTG_UDS_FN(item_removed);
#undef ESTG_UDS_FN

    bool load() {
        if (lib) return true;
        lib = ::dlopen("libunifieddatasourcec.so", RTLD_LAZY);
        if (!lib) {
            std::fprintf(stderr, "[hub] dlopen(libunifieddatasourcec.so) failed: %s\n", ::dlerror());
            return false;
        }
#define ESTG_UDS_LOAD(name)                                                                  \
    do {                                                                                     \
        name = reinterpret_cast<decltype(name)>(::dlsym(lib, "uds_" #name));                 \
        if (!name) {                                                                         \
            std::fprintf(stderr, "[hub] missing symbol uds_%s\n", #name);                    \
            ::dlclose(lib);                                                                  \
            lib = nullptr;                                                                   \
            return false;                                                                    \
        }                                                                                    \
    } while (0)

        ESTG_UDS_LOAD(init);
        ESTG_UDS_LOAD(close);
        ESTG_UDS_LOAD(register_client);
        ESTG_UDS_LOAD(unregister_client);
        ESTG_UDS_LOAD(get_service_status);
        ESTG_UDS_LOAD(account_data_create);
        ESTG_UDS_LOAD(account_data_destroy);
        ESTG_UDS_LOAD(account_data_set_id);
        ESTG_UDS_LOAD(account_data_set_name);
        ESTG_UDS_LOAD(account_data_set_description);
        ESTG_UDS_LOAD(account_data_set_icon);
        ESTG_UDS_LOAD(account_data_set_locked_icon);
        ESTG_UDS_LOAD(account_data_set_supports_compose);
        ESTG_UDS_LOAD(account_data_set_target_name);
        ESTG_UDS_LOAD(account_data_set_type);
        ESTG_UDS_LOAD(account_added);
        ESTG_UDS_LOAD(account_updated);
        ESTG_UDS_LOAD(account_removed);
        ESTG_UDS_LOAD(item_action_data_create);
        ESTG_UDS_LOAD(item_action_data_destroy);
        ESTG_UDS_LOAD(item_action_data_set_action);
        ESTG_UDS_LOAD(item_action_data_set_target);
        ESTG_UDS_LOAD(item_action_data_set_type);
        ESTG_UDS_LOAD(item_action_data_set_title);
        ESTG_UDS_LOAD(item_action_data_set_image_source);
        ESTG_UDS_LOAD(item_action_data_set_mime_type);
        ESTG_UDS_LOAD(item_action_data_set_placement);
        ESTG_UDS_LOAD(item_action_data_set_context_mask);
        ESTG_UDS_LOAD(register_item_context_action);
        ESTG_UDS_LOAD(inbox_item_data_create);
        ESTG_UDS_LOAD(inbox_item_data_destroy);
        ESTG_UDS_LOAD(inbox_item_data_set_account_id);
        ESTG_UDS_LOAD(inbox_item_data_set_source_id);
        ESTG_UDS_LOAD(inbox_item_data_set_sync_id);
        ESTG_UDS_LOAD(inbox_item_data_set_name);
        ESTG_UDS_LOAD(inbox_item_data_set_description);
        ESTG_UDS_LOAD(inbox_item_data_set_icon);
        ESTG_UDS_LOAD(inbox_item_data_set_mime_type);
        ESTG_UDS_LOAD(inbox_item_data_set_user_data);
        ESTG_UDS_LOAD(inbox_item_data_set_timestamp);
        ESTG_UDS_LOAD(inbox_item_data_set_unread_count);
        ESTG_UDS_LOAD(inbox_item_data_set_total_count);
        ESTG_UDS_LOAD(inbox_item_data_set_context_state);
        ESTG_UDS_LOAD(inbox_item_data_set_notification_state);
        ESTG_UDS_LOAD(item_added);
        ESTG_UDS_LOAD(item_updated);
        ESTG_UDS_LOAD(item_removed);
#undef ESTG_UDS_LOAD
        return true;
    }
};

class HubUdsQnx final : public IHubBackend {
public:
    ~HubUdsQnx() override { close(); }

    bool openAndRegisterAccount(const std::string& asset_base_path) override {
        std::lock_guard<std::mutex> lock(mutex_);
        asset_path_ = asset_base_path;
        if (!uds_.load()) return false;
        return ensureConnectedLocked();
    }

    void close() override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ctx_ && uds_.lib) {
            uds_.close(&ctx_);
            ctx_ = nullptr;
        }
        registered_ = false;
    }

    bool isAvailable() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return registered_ && ctx_ != nullptr;
    }

    bool syncChatItem(const core::Chat& chat, bool is_new) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ensureConnectedLocked()) return false;

        std::string source_id = core::HubMapper::makeSourceId(chat.chat_id);
        uds_inbox_item_data_t* item = uds_.inbox_item_data_create();
        if (!item) return false;

        core::Json udata = core::Json::object();
        udata["chat_id"] = chat.chat_id;
        udata["sourceId"] = source_id;
        std::string udata_str = udata.dump();

        uds_.inbox_item_data_set_account_id(item, core::HubMapper::kHubAccountId);
        uds_.inbox_item_data_set_source_id(item, const_cast<char*>(source_id.c_str()));
        uds_.inbox_item_data_set_sync_id(item, const_cast<char*>(source_id.c_str()));
        uds_.inbox_item_data_set_name(item, chat.title.c_str());
        uds_.inbox_item_data_set_description(item, chat.last_msg_preview.c_str());
        uds_.inbox_item_data_set_icon(item, chat.unread_count > 0 ? "hub_unread.png" : "hub_read.png");
        uds_.inbox_item_data_set_mime_type(item, core::HubMapper::kHubMimeType);
        uds_.inbox_item_data_set_user_data(item, udata_str.c_str());
        uds_.inbox_item_data_set_timestamp(item, static_cast<long long int>(chat.last_msg_date) * 1000LL);
        uds_.inbox_item_data_set_unread_count(item, chat.unread_count);
        uds_.inbox_item_data_set_total_count(item, chat.unread_count > 0 ? chat.unread_count : 1);
        uds_.inbox_item_data_set_context_state(item, core::HubMapper::contextMaskForUnreadCount(chat.unread_count));
        uds_.inbox_item_data_set_notification_state(item, !chat.is_muted && chat.unread_count > 0);

        int rc = is_new ? uds_.item_added(ctx_, item) : uds_.item_updated(ctx_, item);
        if (rc != UDS_SUCCESS) {
            rc = is_new ? uds_.item_updated(ctx_, item) : uds_.item_added(ctx_, item);
        }
        uds_.inbox_item_data_destroy(item);
        return rc == UDS_SUCCESS;
    }

    bool removeChatItem(std::int64_t chat_id) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ensureConnectedLocked()) return false;
        std::string source_id = core::HubMapper::makeSourceId(chat_id);
        int rc = uds_.item_removed(ctx_, core::HubMapper::kHubAccountId, const_cast<char*>(source_id.c_str()));
        return rc == UDS_SUCCESS;
    }

    bool removeAccount() override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ctx_ || !uds_.lib) return false;
        int rc = uds_.account_removed(ctx_, core::HubMapper::kHubAccountId);
        return rc == UDS_SUCCESS;
    }

    void postNotification(const HubNotificationEvent& ev) override {
        notification_message_t* msg = nullptr;
        if (notification_message_create(&msg) != BPS_SUCCESS || !msg) return;

        std::string item_id = core::HubMapper::makeSourceId(ev.chat_id);
        std::string uri = std::string("pim:") + core::HubMapper::kHubMimeType + "?chat_id=" + std::to_string(ev.chat_id);
        core::Json payload = core::Json::object();
        payload["chat_id"] = ev.chat_id;
        payload["sourceId"] = item_id;
        std::string p_str = payload.dump();

        notification_message_set_item_id(msg, item_id.c_str());
        notification_message_set_title(msg, ev.title.c_str());
        notification_message_set_subtitle(msg, ev.preview.c_str());
        notification_message_set_invocation_target(msg, "com.estagiarius.estagigram");
        notification_message_set_invocation_action(msg, "bb.action.VIEW");
        notification_message_set_invocation_type(msg, core::HubMapper::kHubMimeType);
        notification_message_set_invocation_payload_uri(msg, uri.c_str());
        notification_message_set_invocation_payload(msg, p_str.data(), static_cast<int>(p_str.size()));

        notification_notify(msg);
        notification_message_destroy(&msg);
    }

private:
    mutable std::mutex mutex_{};
    UdsApi uds_{};
    uds_context_t ctx_{nullptr};
    std::string asset_path_{};
    bool registered_{false};

    bool ensureConnectedLocked() {
        if (!uds_.lib && !uds_.load()) return false;
        if (ctx_ && registered_) {
            if (uds_.get_service_status(ctx_) == UDS_SUCCESS) {
                return true;
            }
            uds_.close(&ctx_);
            ctx_ = nullptr;
            registered_ = false;
        }
        if (!ctx_) {
            if (uds_.init(&ctx_, false) != UDS_SUCCESS || !ctx_) return false;
        }
        int reg_rc = uds_.register_client(ctx_, "com.estagiarius.estagigram.service", "app/native", asset_path_.c_str());
        if (reg_rc != UDS_SUCCESS) {
            return false;
        }

        uds_account_data_t* acc = uds_.account_data_create();
        if (!acc) return false;
        uds_.account_data_set_id(acc, core::HubMapper::kHubAccountId);
        uds_.account_data_set_name(acc, "Estagigram");
        uds_.account_data_set_description(acc, "Telegram");
        uds_.account_data_set_icon(acc, "hub_account.png");
        uds_.account_data_set_locked_icon(acc, "hub_account.png");
        uds_.account_data_set_supports_compose(acc, true);
        uds_.account_data_set_target_name(acc, "com.estagiarius.estagigram.service");
        uds_.account_data_set_type(acc, UDS_ACCOUNT_TYPE_IM);
        int arc = uds_.account_added(ctx_, acc);
        if (arc != UDS_SUCCESS) {
            arc = uds_.account_updated(ctx_, acc);
        }
        uds_.account_data_destroy(acc);

        auto regAction = [&](const char* action, const char* target, const char* target_type,
                             const char* title, const char* img, uds_placement_type_t place, unsigned int mask) {
            uds_item_action_data_t* act = uds_.item_action_data_create();
            if (!act) return;
            uds_.item_action_data_set_action(act, action);
            uds_.item_action_data_set_target(act, target);
            uds_.item_action_data_set_type(act, target_type);
            uds_.item_action_data_set_title(act, title);
            uds_.item_action_data_set_image_source(act, img);
            uds_.item_action_data_set_mime_type(act, core::HubMapper::kHubMimeType);
            uds_.item_action_data_set_placement(act, place);
            uds_.item_action_data_set_context_mask(act, mask);
            uds_.register_item_context_action(ctx_, core::HubMapper::kHubAccountId, act);
            uds_.item_action_data_destroy(act);
        };

        // Resposta Rapida direto na barra de acao do item no Hub (card.composer)
        regAction(core::HubMapper::kActionQuickReply, "com.estagiarius.estagigram.card.reply", "card.composer",
                  "Resposta Rapida", "action_reply.png", UDS_PLACEMENT_BAR, 3U);
        // Marcar lido / nao lido em background no service headless
        regAction(core::HubMapper::kActionMarkRead, "com.estagiarius.estagigram.service", "service",
                  "Marcar como lido", "action_markread.png", UDS_PLACEMENT_OVERFLOW, 1U);
        regAction(core::HubMapper::kActionMarkUnread, "com.estagiarius.estagigram.service", "service",
                  "Marcar nao lido", "action_markunread.png", UDS_PLACEMENT_OVERFLOW, 2U);

        registered_ = (arc == UDS_SUCCESS);
        return registered_;
    }
};

} // namespace

std::unique_ptr<IHubBackend> createQnxHubBackend() {
    return std::make_unique<HubUdsQnx>();
}

} // namespace estagigram::engine

#else

namespace estagigram::engine {
std::unique_ptr<IHubBackend> createQnxHubBackend() {
    return createMockHubBackend();
}
} // namespace estagigram::engine

#endif
