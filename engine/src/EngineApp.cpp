/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/EngineApp.hpp"
#include "estagigram/core/EntityFormatter.hpp"
#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/MediaCodecs.hpp"
#include "estagigram/core/RetryPolicy.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <unistd.h>

namespace estagigram::engine {
namespace {

core::Json makeError(const std::string& code, const std::string& msg, int retry_after = 0) {
    core::Json wrap = core::Json::object();
    core::Json err = core::Json::object();
    err["code"] = code;
    err["message"] = msg;
    if (retry_after > 0) err["retry_after_sec"] = retry_after;
    wrap["error"] = std::move(err);
    return wrap;
}

core::Json chatToJson(const core::Chat& c) {
    core::Json j = core::Json::object();
    j["chat_id"] = c.chat_id;
    j["chat_type"] = c.chat_type;
    j["title"] = c.title;
    j["username"] = c.username;
    j["avatar_local_path"] = c.avatar_local_path;
    j["is_pinned"] = c.is_pinned;
    j["is_archived"] = c.is_archived;
    j["is_muted"] = c.is_muted;
    j["unread_count"] = c.unread_count;
    j["last_msg_id"] = c.last_msg_id;
    j["last_msg_preview"] = c.last_msg_preview;
    j["last_msg_sender"] = c.last_msg_sender;
    j["last_msg_date"] = c.last_msg_date;
    j["last_msg_is_out"] = c.last_msg_is_out;
    j["last_msg_send_state"] = core::sendStateToString(c.last_msg_send_state);
    j["read_inbox_max_id"] = c.read_inbox_max_id;
    j["read_outbox_max_id"] = c.read_outbox_max_id;
    j["sort_order"] = c.sort_order;
    j["draft_text"] = c.draft_text;
    return j;
}

core::Json messageToJson(const core::Message& m) {
    core::Json j = core::Json::object();
    j["chat_id"] = m.chat_id;
    j["msg_id"] = m.msg_id;
    j["client_uuid"] = m.client_uuid;
    j["sender_id"] = m.sender_id;
    j["sender_name"] = m.sender_name;
    j["is_outgoing"] = m.is_outgoing;
    j["content_type"] = core::contentTypeToString(m.content_type);
    j["text_plain"] = m.text_plain;
    j["entities_json"] = m.entities_json;
    j["html"] = core::EntityFormatter::toCascadesHtml(
        m.text_plain, core::EntityFormatter::deserializeEntitiesJson(m.entities_json));
    j["reply_to_msg_id"] = m.reply_to_msg_id;
    j["reply_preview_text"] = m.reply_preview_text;
    j["forward_from_name"] = m.forward_from_name;
    j["is_edited"] = m.is_edited;
    j["send_state"] = core::sendStateToString(m.send_state);
    j["media_local_path"] = m.media_local_path;
    j["media_thumb_path"] = m.media_thumb_path;
    j["media_mime"] = m.media_mime;
    j["media_file_name"] = m.media_file_name;
    j["media_size_bytes"] = m.media_size_bytes;
    j["media_duration_sec"] = m.media_duration_sec;
    j["media_width"] = m.media_width;
    j["media_height"] = m.media_height;
    j["voice_waveform_json"] = m.voice_waveform_json;
    j["web_preview_url"] = m.web_preview_url;
    j["web_preview_title"] = m.web_preview_title;
    j["web_preview_desc"] = m.web_preview_desc;
    j["created_at"] = m.created_at;
    j["edited_at"] = m.edited_at;
    return j;
}

} // namespace

EngineApp::EngineApp(std::unique_ptr<ITelegramBackend> tg, std::unique_ptr<IHubBackend> hub)
    : tg_(std::move(tg))
    , hub_(std::move(hub)) {}

EngineApp::~EngineApp() {
    stop();
}

bool EngineApp::start(const EngineOptions& opts, std::string* error) {
    stop();
    opts_ = opts;

    std::error_code ec;
    std::filesystem::create_directories(opts_.data_dir, ec);
    std::filesystem::create_directories(opts_.data_dir + "/files", ec);
    std::filesystem::create_directories(opts_.data_dir + "/logs", ec);

    std::string db_path = opts_.data_dir + "/estagigram.db";
    if (!db_.open(db_path, error)) {
        return false;
    }

    cache_ = std::make_unique<core::CacheManager>(db_);
    outbox_ = std::make_unique<core::OutboxManager>(db_);
    outbox_->recoverInFlight();

    power_mode_ = core::powerModeFromString(db_.getSettingOr("power_mode", "realtime"));

    token_ = core::IpcFraming::generateHexToken(32);
    if (!ipc_.start(token_, [this](int cid, const std::string& m, const core::Json& p) {
            return handleCommand(cid, m, p);
        }, opts_.requested_ipc_port)) {
        if (error) *error = "Falha ao iniciar IpcServer loopback";
        return false;
    }

    descriptor_path_ = opts_.data_dir + "/engine.json";
    core::EngineDescriptor desc;
    desc.pid = static_cast<int>(::getpid());
    desc.host = "127.0.0.1";
    desc.port = ipc_.port();
    desc.protocol_version = 1;
    desc.token = token_;
    if (!core::IpcFraming::writeEngineDescriptorAtomic(descriptor_path_, desc)) {
        if (error) *error = "Falha ao gravar engine.json";
        ipc_.stop();
        return false;
    }

    if (opts_.enable_hub && hub_) {
        std::string res_hub = opts_.asset_dir.empty() ? "res_hub" : opts_.asset_dir;
        hub_->openAndRegisterAccount(res_hub);
    }

    BackendConfig bcfg;
    bcfg.api_id = opts_.api_id;
    bcfg.api_hash = opts_.api_hash;
    bcfg.use_test_dc = opts_.use_test_dc;
    bcfg.data_dir = opts_.data_dir;
    bcfg.files_dir = opts_.data_dir + "/files";

    if (tg_) {
        tg_->start(bcfg, [this](const core::Json& upd) { handleBackendUpdate(upd); });
    }

    running_.store(true);
    worker_thread_ = std::thread(&EngineApp::workerLoop, this);
    return true;
}

void EngineApp::stop() {
    bool expected = true;
    if (running_.compare_exchange_strong(expected, false)) {
        if (worker_thread_.joinable()) {
            worker_thread_.join();
        }
    }
    if (tg_) tg_->stop();
    if (hub_) hub_->close();
    ipc_.stop();
    if (!descriptor_path_.empty()) {
        std::error_code ec;
        std::filesystem::remove(descriptor_path_, ec);
    }
    db_.close();
}

void EngineApp::requestStop() {
    running_.store(false);
}

void EngineApp::waitUntilStopped() {
    while (running_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void EngineApp::handleInvokeAction(const InvokeActionEvent& ev) {
    auto cid = core::HubMapper::parseChatIdFromInvokePayload(ev.uri, ev.data);
    if (ev.action == core::HubMapper::kActionMarkRead && cid) {
        auto ch = db_.getChat(*cid);
        if (ch) {
            db_.markChatRead(*cid, ch->last_msg_id);
            ch->unread_count = 0;
            syncChatToHub(*ch, false);
        }
        return;
    }
    if (ev.action == core::HubMapper::kActionMarkUnread && cid) {
        db_.markChatUnread(*cid, 1);
        auto ch = db_.getChat(*cid);
        if (ch) syncChatToHub(*ch, false);
        return;
    }
    if (ev.action == "bb.action.DELETE" && cid) {
        if (hub_) hub_->removeChatItem(*cid);
        db_.markHubSyncRemoved(*cid);
        return;
    }
    if (ev.action == "bb.action.MARKPRIORREAD") {
        auto entries = db_.listHubSyncEntries();
        for (const auto& e : entries) {
            auto ch = db_.getChat(e.chat_id);
            if (ch && ch->unread_count > 0) {
                db_.markChatRead(ch->chat_id, ch->last_msg_id);
                ch->unread_count = 0;
                syncChatToHub(*ch, false);
            }
        }
        return;
    }
    if (ev.action == "bb.action.system.TIMER_FIRED") {
        if (tg_) tg_->setNetworkType("wifi");
        drainOutboxOnce();
    }
}

void EngineApp::handleNetworkChange(const std::string& net_type) {
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        network_state_ = (net_type == "offline") ? "offline" : "ready";
    }
    if (tg_) tg_->setNetworkType(net_type);

    core::Json ev = core::Json::object();
    ev["state"] = (net_type == "offline") ? "offline" : "ready";
    ev["net_type"] = net_type;
    ipc_.broadcastEvent("network.state_changed", ev);

    if (net_type != "offline") {
        drainOutboxOnce();
    }
}

void EngineApp::workerLoop() {
    while (running_.load()) {
        drainOutboxOnce();
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

void EngineApp::drainOutboxOnce() {
    if (!outbox_ || !tg_) return;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (network_state_ == "offline") return;
    }
    std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    auto items = outbox_->dueItems(now, 16);
    for (const auto& item : items) {
        dispatchOutboxItem(item);
    }
}

void EngineApp::dispatchOutboxItem(const core::OutboxItem& item) {
    auto payload = core::Json::parse(item.payload_json);
    if (!payload || !payload->isObject()) {
        outbox_->markCompleted(item.client_uuid);
        return;
    }

    if (item.action_type == "send_text" || item.action_type == "send_voice" || item.action_type == "send_media") {
        core::Json req = core::Json::object();
        req["@type"] = "sendMessage";
        req["@extra"] = item.client_uuid;
        req["chat_id"] = item.chat_id;
        req["client_uuid"] = item.client_uuid;
        req["text_plain"] = payload->getString("text_plain");
        req["entities_json"] = payload->getString("entities_json", "[]");
        req["reply_to_msg_id"] = payload->getInt("reply_to_msg_id", 0);
        if (payload->contains("media_local_path")) {
            req["media_local_path"] = payload->getString("media_local_path");
            req["action_type"] = item.action_type;
        }
        tg_->send(req);
    } else if (item.action_type == "edit_text") {
        core::Json req = core::Json::object();
        req["@type"] = "editMessageText";
        req["@extra"] = item.client_uuid;
        req["chat_id"] = item.chat_id;
        req["msg_id"] = payload->getInt("msg_id");
        req["text_plain"] = payload->getString("text_plain");
        req["entities_json"] = payload->getString("entities_json", "[]");
        tg_->send(req);
        outbox_->markCompleted(item.client_uuid);
    } else if (item.action_type == "delete_msgs") {
        core::Json req = core::Json::object();
        req["@type"] = "deleteMessages";
        req["@extra"] = item.client_uuid;
        req["chat_id"] = item.chat_id;
        req["msg_ids"] = payload->get("msg_ids");
        req["revoke"] = payload->getBool("for_everyone", false);
        tg_->send(req);
        outbox_->markCompleted(item.client_uuid);
    }
}

core::Json EngineApp::handleCommand(int /*client_id*/, const std::string& method, const core::Json& params) {
    if (method == "engine.ping") {
        core::Json r = core::Json::object();
        r["pong"] = true;
        r["pid"] = static_cast<int>(::getpid());
        return r;
    }

    if (method == "engine.status") {
        core::Json r = core::Json::object();
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            r["auth_state"] = auth_state_;
            r["network_state"] = network_state_;
            r["power_mode"] = core::powerModeToString(power_mode_);
        }
        r["hub_available"] = (hub_ && hub_->isAvailable());
        r["clients"] = ipc_.authenticatedClientCount();
        r["pending_outbox"] = static_cast<int>(db_.listAllPendingOutbox().size());
        return r;
    }

    if (method == "auth.get_state") {
        core::Json r = core::Json::object();
        std::lock_guard<std::mutex> lock(state_mutex_);
        r["state"] = auth_state_;
        r["hint"] = auth_hint_;
        return r;
    }

    if (method == "auth.set_phone") {
        std::string phone = params.getString("phone");
        if (phone.empty()) return makeError("INVALID_PHONE", "Informe o numero de telefone com DDI.");
        core::Json req = core::Json::object();
        req["@type"] = "setAuthenticationPhoneNumber";
        req["phone_number"] = phone;
        if (tg_) tg_->send(req);
        core::Json r = core::Json::object();
        r["submitted"] = true;
        return r;
    }

    if (method == "auth.check_code") {
        std::string code = params.getString("code");
        core::Json req = core::Json::object();
        req["@type"] = "checkAuthenticationCode";
        req["code"] = code;
        if (tg_) tg_->send(req);
        core::Json r = core::Json::object();
        r["submitted"] = true;
        return r;
    }

    if (method == "auth.check_password") {
        std::string pwd = params.getString("password");
        core::Json req = core::Json::object();
        req["@type"] = "checkAuthenticationPassword";
        req["password"] = pwd;
        if (tg_) tg_->send(req);
        core::Json r = core::Json::object();
        r["submitted"] = true;
        return r;
    }

    if (method == "auth.logout") {
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "logOut";
            tg_->send(req);
        }
        if (hub_) hub_->removeAccount();
        db_.wipeSessionData();
        if (params.getBool("clear_cache", true) && cache_) {
            cache_->clearCache(true);
        }
        core::Json r = core::Json::object();
        r["logged_out"] = true;
        return r;
    }

    if (method == "folders.list") {
        auto folders = db_.listFolders();
        core::Json arr = core::Json::array();
        for (const auto& f : folders) {
            core::Json jf = core::Json::object();
            jf["folder_id"] = f.folder_id;
            jf["title"] = f.title;
            jf["sort_index"] = f.sort_index;
            arr.pushBack(std::move(jf));
        }
        core::Json r = core::Json::object();
        r["folders"] = std::move(arr);
        return r;
    }

    if (method == "chats.list") {
        std::int64_t folder_id = params.getInt("folder_id", 0);
        int limit = static_cast<int>(params.getInt("limit", 50));
        int offset = static_cast<int>(params.getInt("offset", 0));
        auto chats = db_.listChats(folder_id, limit, offset);
        core::Json arr = core::Json::array();
        for (const auto& c : chats) arr.pushBack(chatToJson(c));
        core::Json r = core::Json::object();
        r["chats"] = std::move(arr);
        return r;
    }

    if (method == "chats.get" || method == "chats.peek") {
        std::int64_t chat_id = params.getInt("chat_id");
        int limit = static_cast<int>(params.getInt("limit", method == "chats.peek" ? 5 : 20));
        auto ch = db_.getChat(chat_id);
        if (!ch) return makeError("CHAT_NOT_FOUND", "Chat nao encontrado.");
        auto msgs = db_.listMessages(chat_id, 0, limit);
        core::Json arr = core::Json::array();
        for (const auto& m : msgs) arr.pushBack(messageToJson(m));
        core::Json r = core::Json::object();
        r["chat"] = chatToJson(*ch);
        r["messages"] = std::move(arr);
        return r;
    }

    if (method == "chats.pin") {
        std::int64_t cid = params.getInt("chat_id");
        bool pinned = params.getBool("pinned", true);
        db_.setChatPinned(cid, pinned);
        if (auto ch = db_.getChat(cid)) ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        return core::Json::object();
    }

    if (method == "chats.mute") {
        std::int64_t cid = params.getInt("chat_id");
        bool muted = params.getBool("muted", true);
        db_.setChatMuted(cid, muted);
        if (auto ch = db_.getChat(cid)) ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        return core::Json::object();
    }

    if (method == "chats.mark_read" || method == "messages.mark_read") {
        std::int64_t cid = params.getInt("chat_id");
        auto ch = db_.getChat(cid);
        std::int64_t max_id = params.getInt("max_msg_id", ch ? ch->last_msg_id : 0);
        db_.markChatRead(cid, max_id);
        if (auto updated = db_.getChat(cid)) {
            syncChatToHub(*updated, false);
            ipc_.broadcastEvent("chat.updated", chatToJson(*updated));
        }
        return core::Json::object();
    }

    if (method == "messages.history") {
        std::int64_t cid = params.getInt("chat_id");
        std::int64_t before_id = params.getInt("before_msg_id", 0);
        int limit = static_cast<int>(params.getInt("limit", 50));
        auto msgs = db_.listMessages(cid, before_id, limit);
        core::Json arr = core::Json::array();
        for (const auto& m : msgs) arr.pushBack(messageToJson(m));
        core::Json r = core::Json::object();
        r["messages"] = std::move(arr);
        return r;
    }

    if (method == "messages.send" || method == "hub.quick_reply" || method == "voice.send_wav") {
        std::int64_t cid = params.getInt("chat_id");
        if (cid == 0) return makeError("INVALID_CHAT", "chat_id obrigatorio.");
        std::string raw_text = params.getString("text");
        std::string wav_path = params.getString("wav_path");
        std::string uuid = params.getString("client_uuid");
        if (uuid.empty()) uuid = core::IpcFraming::generateHexToken(12);

        std::string action_type = "send_text";
        core::ContentType ctype = core::ContentType::Text;
        std::string media_path;
        std::string waveform = "[]";
        int duration = static_cast<int>(params.getInt("duration_sec", 0));

        if (method == "voice.send_wav" && !wav_path.empty()) {
            core::WavData wav;
            if (!core::OpusCodec::readWavFile(wav_path, wav)) {
                return makeError("INVALID_WAV", "Falha ao ler gravacao WAV.");
            }
            auto wf = core::OpusCodec::computeWaveform(wav.samples, 32);
            core::Json wf_arr = core::Json::array();
            for (int v : wf) wf_arr.pushBack(v);
            waveform = wf_arr.dump();
            if (duration <= 0 && wav.sample_rate > 0 && wav.channels > 0) {
                duration = static_cast<int>(wav.samples.size() / static_cast<std::size_t>(wav.sample_rate * wav.channels));
            }
            std::string ogg_path = opts_.data_dir + "/files/voice_" + uuid + ".ogg";
            if (!core::OpusCodec::encodePcmToOggOpus(wav, ogg_path)) {
                ogg_path = wav_path;
            }
            action_type = "send_voice";
            ctype = core::ContentType::Voice;
            media_path = ogg_path;
        }

        auto fmt = core::EntityFormatter::parseMarkdown(raw_text);
        std::string ent_json = core::EntityFormatter::serializeEntitiesJson(fmt.entities);

        std::int64_t local_id = 0;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            local_id = next_local_msg_id_--;
        }

        core::Message m;
        m.chat_id = cid;
        m.msg_id = local_id;
        m.client_uuid = uuid;
        m.sender_name = "Eu";
        m.is_outgoing = true;
        m.content_type = ctype;
        m.text_plain = fmt.text_plain;
        m.entities_json = ent_json;
        m.reply_to_msg_id = params.getInt("reply_to_msg_id", 0);
        m.send_state = core::SendState::Sending;
        m.media_local_path = media_path;
        m.media_duration_sec = duration;
        m.voice_waveform_json = waveform;
        m.created_at = static_cast<std::int64_t>(std::time(nullptr));
        db_.upsertMessage(m);

        if (auto ch = db_.getChat(cid)) {
            ch->last_msg_preview = (ctype == core::ContentType::Voice) ? "[Mensagem de voz]" : fmt.text_plain;
            ch->last_msg_date = m.created_at;
            ch->last_msg_is_out = true;
            ch->last_msg_send_state = core::SendState::Sending;
            if (method == "hub.quick_reply" && params.getBool("mark_read", true)) {
                ch->unread_count = 0;
                db_.markChatRead(cid, ch->last_msg_id);
            }
            db_.upsertChat(*ch);
            syncChatToHub(*ch, false);
            ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        }

        ipc_.broadcastEvent("message.added", messageToJson(m));

        core::Json payload = core::Json::object();
        payload["text_plain"] = fmt.text_plain;
        payload["entities_json"] = ent_json;
        payload["reply_to_msg_id"] = m.reply_to_msg_id;
        if (!media_path.empty()) payload["media_local_path"] = media_path;

        core::OutboxItem oi;
        oi.client_uuid = uuid;
        oi.chat_id = cid;
        oi.action_type = action_type;
        oi.payload_json = payload.dump();
        oi.status = "pending";
        oi.created_at = m.created_at;
        outbox_->enqueue(oi);

        drainOutboxOnce();

        core::Json r = core::Json::object();
        r["local_msg_id"] = local_id;
        r["client_uuid"] = uuid;
        r["status"] = "sending";
        return r;
    }

    if (method == "messages.edit") {
        std::int64_t cid = params.getInt("chat_id");
        std::int64_t mid = params.getInt("msg_id");
        auto fmt = core::EntityFormatter::parseMarkdown(params.getString("text"));
        std::string ent_json = core::EntityFormatter::serializeEntitiesJson(fmt.entities);
        std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
        db_.updateMessageText(cid, mid, fmt.text_plain, ent_json, now);

        core::OutboxItem oi;
        oi.client_uuid = core::IpcFraming::generateHexToken(10);
        oi.chat_id = cid;
        oi.action_type = "edit_text";
        core::Json pl = core::Json::object();
        pl["msg_id"] = mid;
        pl["text_plain"] = fmt.text_plain;
        pl["entities_json"] = ent_json;
        oi.payload_json = pl.dump();
        outbox_->enqueue(oi);
        drainOutboxOnce();

        if (auto updated = db_.getMessage(cid, mid)) {
            ipc_.broadcastEvent("message.updated", messageToJson(*updated));
        }
        return core::Json::object();
    }

    if (method == "messages.delete") {
        std::int64_t cid = params.getInt("chat_id");
        std::vector<std::int64_t> ids;
        for (const auto& item : params.get("msg_ids").asArray()) {
            ids.push_back(item.asInt());
        }
        db_.deleteMessages(cid, ids);

        core::OutboxItem oi;
        oi.client_uuid = core::IpcFraming::generateHexToken(10);
        oi.chat_id = cid;
        oi.action_type = "delete_msgs";
        core::Json pl = core::Json::object();
        pl["msg_ids"] = params.get("msg_ids");
        pl["for_everyone"] = params.getBool("for_everyone", false);
        oi.payload_json = pl.dump();
        outbox_->enqueue(oi);
        drainOutboxOnce();

        core::Json ev = core::Json::object();
        ev["chat_id"] = cid;
        ev["msg_ids"] = params.get("msg_ids");
        ipc_.broadcastEvent("message.deleted", ev);
        return core::Json::object();
    }

    if (method == "messages.forward") {
        std::int64_t from_cid = params.getInt("from_chat_id");
        std::int64_t to_cid = params.getInt("to_chat_id");
        std::int64_t msg_id = params.getInt("msg_id");
        auto orig = db_.getMessage(from_cid, msg_id);
        if (!orig) return makeError("MSG_NOT_FOUND", "Mensagem original nao encontrada.");
        core::Message fwd = *orig;
        fwd.chat_id = to_cid;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            fwd.msg_id = next_local_msg_id_--;
        }
        fwd.client_uuid = core::IpcFraming::generateHexToken(12);
        fwd.is_outgoing = true;
        fwd.send_state = core::SendState::Sending;
        fwd.forward_from_name = orig->sender_name.empty() ? "Encaminhada" : orig->sender_name;
        fwd.reply_to_msg_id = 0;
        fwd.created_at = static_cast<std::int64_t>(std::time(nullptr));
        db_.upsertMessage(fwd);
        ipc_.broadcastEvent("message.added", messageToJson(fwd));

        core::OutboxItem oi;
        oi.client_uuid = fwd.client_uuid;
        oi.chat_id = to_cid;
        oi.action_type = "send_text";
        core::Json pl = core::Json::object();
        pl["text_plain"] = fwd.text_plain;
        pl["entities_json"] = fwd.entities_json;
        oi.payload_json = pl.dump();
        outbox_->enqueue(oi);
        drainOutboxOnce();

        core::Json r = core::Json::object();
        r["local_msg_id"] = fwd.msg_id;
        return r;
    }

    if (method == "search.local" || method == "search.in_chat") {
        std::string q = params.getString("query");
        std::int64_t cid = (method == "search.in_chat") ? params.getInt("chat_id") : 0;
        int limit = static_cast<int>(params.getInt("limit", 40));
        auto msgs = db_.searchMessagesFts(q, cid, limit);
        auto chats = (cid == 0) ? db_.searchLocalChats(q, 20) : std::vector<core::Chat>{};
        core::Json r = core::Json::object();
        core::Json m_arr = core::Json::array();
        for (const auto& m : msgs) m_arr.pushBack(messageToJson(m));
        core::Json c_arr = core::Json::array();
        for (const auto& c : chats) c_arr.pushBack(chatToJson(c));
        r["messages"] = std::move(m_arr);
        r["chats"] = std::move(c_arr);
        return r;
    }

    if (method == "search.global") {
        std::string q = params.getString("query");
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "searchPublicChats";
            req["query"] = q;
            tg_->send(req);
        }
        core::Json r = core::Json::object();
        r["requested"] = true;
        return r;
    }

    if (method == "proxy.list") {
        auto list = db_.listProxies();
        core::Json arr = core::Json::array();
        for (const auto& p : list) {
            core::Json jp = core::Json::object();
            jp["proxy_id"] = p.proxy_id;
            jp["server"] = p.server;
            jp["port"] = p.port;
            jp["proxy_type"] = p.proxy_type;
            jp["username"] = p.username;
            jp["is_enabled"] = p.is_enabled;
            jp["last_ping_ms"] = p.last_ping_ms;
            arr.pushBack(std::move(jp));
        }
        core::Json r = core::Json::object();
        r["proxies"] = std::move(arr);
        return r;
    }

    if (method == "proxy.upsert") {
        core::ProxyConfig p;
        p.proxy_id = params.getInt("proxy_id", 1);
        p.server = params.getString("server");
        p.port = static_cast<int>(params.getInt("port", 1080));
        p.proxy_type = params.getString("proxy_type", "socks5");
        p.username = params.getString("username");
        p.secret_or_password = params.getString("secret_or_password");
        p.is_enabled = params.getBool("is_enabled", false);
        if (p.server.empty() || p.port < 1 || p.port > 65535) {
            return makeError("INVALID_PROXY", "Servidor ou porta invalidos.");
        }
        db_.upsertProxy(p);
        if (p.is_enabled) db_.enableProxy(p.proxy_id);
        return core::Json::object();
    }

    if (method == "proxy.enable") {
        std::int64_t pid = params.getInt("proxy_id", 0);
        if (pid <= 0) db_.disableAllProxies();
        else db_.enableProxy(pid);
        return core::Json::object();
    }

    if (method == "storage.stats") {
        auto st = cache_->stats();
        core::Json r = core::Json::object();
        r["total_bytes"] = st.total_bytes;
        r["limit_bytes"] = st.limit_bytes;
        r["file_count"] = st.file_count;
        r["download_base_dir"] = st.download_base_dir;
        return r;
    }

    if (method == "storage.set_dir") {
        cache_->setDownloadBaseDir(params.getString("dir"));
        if (params.contains("cache_limit_mb")) {
            cache_->setCacheLimitMb(params.getInt("cache_limit_mb", 256));
        }
        return core::Json::object();
    }

    if (method == "storage.clear_cache") {
        int removed = cache_->clearCache(params.getBool("include_pinned", false));
        core::Json r = core::Json::object();
        r["removed"] = removed;
        return r;
    }

    if (method == "settings.set_power_mode") {
        core::PowerMode m = core::powerModeFromString(params.getString("mode", "realtime"));
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            power_mode_ = m;
        }
        db_.setSetting("power_mode", core::powerModeToString(m));
        notifyPowerMode(m);
        return core::Json::object();
    }

    if (method == "test.simulate_network") {
        handleNetworkChange(params.getString("net_type", "wifi"));
        return core::Json::object();
    }

    if (method == "test.forward_to_backend") {
        if (tg_) tg_->send(params);
        return core::Json::object();
    }

    return makeError("UNKNOWN_METHOD", "Metodo IPC nao suportado: " + method);
}

void EngineApp::handleBackendUpdate(const core::Json& u) {
    std::string type = u.getString("@type");

    if (type == "updateAuthorizationState") {
        std::string st = u.getString("state");
        std::string hint = u.getString("hint");
        if (st.empty() && u.contains("authorization_state")) {
            const auto& ast = u.get("authorization_state");
            std::string t = ast.getString("@type");
            if (t == "authorizationStateWaitPhoneNumber") st = "wait_phone";
            else if (t == "authorizationStateWaitCode") st = "wait_code";
            else if (t == "authorizationStateWaitPassword") {
                st = "wait_password";
                hint = ast.getString("password_hint");
            } else if (t == "authorizationStateReady") st = "ready";
            else if (t == "authorizationStateClosed") st = "closed";
        }
        if (!st.empty()) {
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                auth_state_ = st;
                auth_hint_ = hint;
            }
            core::Json ev = core::Json::object();
            ev["state"] = st;
            if (!hint.empty()) ev["hint"] = hint;
            ipc_.broadcastEvent("auth.state_changed", ev);
        }
        return;
    }

    if (type == "updateChatFolders") {
        core::ChatFolder f;
        f.folder_id = u.getInt("folder_id");
        f.title = u.getString("title");
        f.sort_index = static_cast<int>(u.getInt("sort_index", 0));
        db_.upsertFolder(f);
        std::vector<std::int64_t> cids;
        for (const auto& cid : u.get("chat_ids").asArray()) cids.push_back(cid.asInt());
        db_.setFolderChats(f.folder_id, cids);
        ipc_.broadcastEvent("folders.updated", u);
        return;
    }

    if (type == "updateNewChat") {
        core::Chat c;
        c.chat_id = u.getInt("chat_id");
        c.chat_type = u.getString("chat_type", "private");
        c.title = u.getString("title");
        c.username = u.getString("username");
        c.is_pinned = u.getBool("is_pinned", false);
        c.is_muted = u.getBool("is_muted", false);
        c.unread_count = static_cast<int>(u.getInt("unread_count", 0));
        c.last_msg_id = u.getInt("last_msg_id", 0);
        c.last_msg_preview = u.getString("last_msg_preview");
        c.last_msg_date = u.getInt("last_msg_date", 0);
        c.sort_order = u.getInt("sort_order", 0);
        db_.upsertChat(c);
        syncChatToHub(c, false);
        ipc_.broadcastEvent("chat.updated", chatToJson(c));
        return;
    }

    if (type == "updateNewMessage") {
        core::Message m;
        m.chat_id = u.getInt("chat_id");
        m.msg_id = u.getInt("msg_id");
        m.sender_id = u.getInt("sender_id");
        m.sender_name = u.getString("sender_name");
        m.is_outgoing = u.getBool("is_outgoing", false);
        m.content_type = core::contentTypeFromString(u.getString("content_type", "text"));
        m.text_plain = u.getString("text_plain");
        if (m.content_type == core::ContentType::Unsupported && m.text_plain.empty()) {
            m.text_plain = core::EntityFormatter::unsupportedFallbackText();
        }
        m.created_at = u.getInt("created_at", static_cast<std::int64_t>(std::time(nullptr)));
        db_.upsertMessage(m);

        if (auto ch = db_.getChat(m.chat_id)) {
            ch->last_msg_id = m.msg_id;
            ch->last_msg_preview = m.text_plain;
            ch->last_msg_sender = m.sender_name;
            ch->last_msg_date = m.created_at;
            ch->last_msg_is_out = m.is_outgoing;
            if (!m.is_outgoing) ch->unread_count += 1;
            db_.upsertChat(*ch);
            syncChatToHub(*ch, !m.is_outgoing && !ch->is_muted);
            ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        }
        ipc_.broadcastEvent("message.added", messageToJson(m));
        return;
    }

    if (type == "updateMessageSendSucceeded") {
        std::int64_t cid = u.getInt("chat_id");
        std::string uuid = u.getString("client_uuid");
        std::int64_t sid = u.getInt("msg_id");
        db_.reconcileLocalMessage(cid, uuid, sid, core::SendState::Sent);
        if (outbox_ && !uuid.empty()) outbox_->markCompleted(uuid);
        if (auto m = db_.getMessage(cid, sid)) {
            ipc_.broadcastEvent("message.updated", messageToJson(*m));
        }
        return;
    }

    if (type == "updateChatReadOutbox") {
        std::int64_t cid = u.getInt("chat_id");
        std::int64_t max_id = u.getInt("last_read_outbox_message_id");
        if (auto ch = db_.getChat(cid)) {
            ch->read_outbox_max_id = std::max(ch->read_outbox_max_id, max_id);
            if (ch->last_msg_is_out && ch->last_msg_id <= max_id) {
                ch->last_msg_send_state = core::SendState::Read;
            }
            db_.upsertChat(*ch);
            ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        }
        db_.updateMessageSendState(cid, max_id, core::SendState::Read);
        if (auto m = db_.getMessage(cid, max_id)) {
            ipc_.broadcastEvent("message.updated", messageToJson(*m));
        }
        return;
    }

    if (type == "updateMessageContent") {
        std::int64_t cid = u.getInt("chat_id");
        std::int64_t mid = u.getInt("msg_id");
        db_.updateMessageText(cid, mid, u.getString("text_plain"), u.getString("entities_json", "[]"),
                              u.getInt("edited_at", static_cast<std::int64_t>(std::time(nullptr))));
        if (auto m = db_.getMessage(cid, mid)) {
            ipc_.broadcastEvent("message.updated", messageToJson(*m));
        }
        return;
    }

    if (type == "updateDeleteMessages") {
        std::int64_t cid = u.getInt("chat_id");
        std::vector<std::int64_t> ids;
        for (const auto& item : u.get("msg_ids").asArray()) ids.push_back(item.asInt());
        db_.deleteMessages(cid, ids);
        ipc_.broadcastEvent("message.deleted", u);
        return;
    }

    if (type == "chats") {
        ipc_.broadcastEvent("search.global_results", u);
        return;
    }

    if (type == "error") {
        int code = static_cast<int>(u.getInt("code"));
        std::string extra = u.getString("@extra");
        std::string msg = u.getString("message");
        std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
        if (code == 420 && !extra.empty() && outbox_) {
            int retry_after = static_cast<int>(u.getInt("retry_after_sec", 5));
            core::OutboxItem dummy;
            dummy.client_uuid = extra;
            outbox_->markFloodWait(dummy, now, retry_after);
            core::Json ev = core::Json::object();
            ev["state"] = "flood_wait";
            ev["retry_after_sec"] = retry_after;
            ipc_.broadcastEvent("network.state_changed", ev);
        } else if (!extra.empty() && outbox_) {
            core::OutboxItem dummy;
            dummy.client_uuid = extra;
            outbox_->markAttemptFailed(dummy, now, msg);
        }
    }
}

void EngineApp::syncChatToHub(const core::Chat& chat, bool notify) {
    if (!opts_.enable_hub || !hub_ || !hub_->isAvailable()) return;
    auto existing = db_.getHubSyncByChat(chat.chat_id);
    bool is_new = (!existing || !existing->is_present_in_hub);
    if (hub_->syncChatItem(chat, is_new)) {
        core::HubSyncEntry entry;
        entry.chat_id = chat.chat_id;
        entry.hub_source_id = core::HubMapper::makeSourceId(chat.chat_id);
        entry.hub_sync_id = entry.hub_source_id;
        entry.last_msg_id = chat.last_msg_id;
        entry.unread_count = chat.unread_count;
        entry.is_present_in_hub = true;
        db_.upsertHubSync(entry);
    }
    if (notify) {
        HubNotificationEvent ev;
        ev.chat_id = chat.chat_id;
        ev.title = chat.title;
        ev.preview = chat.last_msg_preview;
        ev.timestamp = chat.last_msg_date;
        ev.unread_count = chat.unread_count;
        hub_->postNotification(ev);
    }
}

void EngineApp::notifyPowerMode(core::PowerMode mode) {
    core::Json ev = core::Json::object();
    ev["mode"] = core::powerModeToString(mode);
    ipc_.broadcastEvent("engine.power_mode_changed", ev);
}

} // namespace estagigram::engine
