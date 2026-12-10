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
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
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

std::string trimAscii(const std::string& s) {
    std::size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    std::size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string fileExtLower(const std::string& path) {
    auto slash = path.find_last_of('/');
    auto dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
    return toLowerAscii(path.substr(dot));
}

core::ContentType detectContentTypeForPath(const std::string& path) {
    std::string ext = fileExtLower(path);
    if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") return core::ContentType::Photo;
    if (ext == ".mp4" || ext == ".mov" || ext == ".mkv") return core::ContentType::Video;
    if (ext == ".ogg" || ext == ".oga") return core::ContentType::Voice;
    if (ext == ".webp") return core::ContentType::Sticker;
    return core::ContentType::Document;
}

bool isValidApiHash(const std::string& h) {
    if (h.size() < 16 || h.size() > 64) return false;
    for (char c : h) {
        if (!std::isalnum(static_cast<unsigned char>(c))) return false;
    }
    return true;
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
    j["media_file_id"] = m.media_file_id;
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

void EngineApp::loadRuntimeApiCredentials() {
    FILE* f = std::fopen(api_config_path_.c_str(), "rb");
    if (!f) return;
    std::string raw;
    char buf[512];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        raw.append(buf, n);
        if (raw.size() > 8192) break;
    }
    std::fclose(f);

    auto parsed = core::Json::parse(raw);
    if (!parsed || !parsed->isObject()) return;
    int aid = static_cast<int>(parsed->getInt("api_id", 0));
    std::string ahash = trimAscii(parsed->getString("api_hash"));
    if (aid > 0 && isValidApiHash(ahash)) {
        opts_.api_id = aid;
        opts_.api_hash = ahash;
        if (parsed->contains("use_test_dc")) {
            opts_.use_test_dc = parsed->getBool("use_test_dc", false);
        }
    }
}

bool EngineApp::saveRuntimeApiCredentials(int api_id, const std::string& api_hash, bool use_test_dc) {
    if (api_config_path_.empty()) return false;
    core::Json j = core::Json::object();
    j["api_id"] = api_id;
    j["api_hash"] = api_hash;
    j["use_test_dc"] = use_test_dc;
    std::string data = j.dump(2) + "\n";

    std::string tmp = api_config_path_ + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return false;
    std::size_t off = 0;
    bool ok = true;
    while (off < data.size()) {
        ssize_t w = ::write(fd, data.data() + off, data.size() - off);
        if (w <= 0) {
            ok = false;
            break;
        }
        off += static_cast<std::size_t>(w);
    }
    ::fchmod(fd, 0600);
    ::close(fd);
    if (!ok || ::rename(tmp.c_str(), api_config_path_.c_str()) != 0) {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return false;
    }
    ::chmod(api_config_path_.c_str(), 0600);
    return true;
}

void EngineApp::ensureChatExistsForMessage(std::int64_t chat_id) {
    if (chat_id == 0 || db_.getChat(chat_id)) return;
    core::Chat placeholder;
    placeholder.chat_id = chat_id;
    placeholder.chat_type = (chat_id < 0) ? "supergroup" : "private";
    placeholder.title = "Conversa " + std::to_string(chat_id);
    db_.upsertChat(placeholder);
    if (tg_) {
        core::Json req = core::Json::object();
        req["@type"] = "getChat";
        req["chat_id"] = chat_id;
        tg_->send(req);
    }
}

bool EngineApp::start(const EngineOptions& opts, std::string* error) {
    stop();
    opts_ = opts;
    opts_.api_hash = trimAscii(opts_.api_hash);
    opts_.api_credentials_embedded = (opts_.api_id > 0 && isValidApiHash(opts_.api_hash));

    std::error_code ec;
    std::filesystem::create_directories(opts_.data_dir, ec);
    std::filesystem::create_directories(opts_.data_dir + "/files", ec);
    std::filesystem::create_directories(opts_.data_dir + "/logs", ec);

    api_config_path_ = opts_.data_dir + "/telegram_api.json";
    if (!opts_.api_credentials_embedded) {
        loadRuntimeApiCredentials();
    }

    std::string db_path = opts_.data_dir + "/estagigram.db";
    if (!db_.open(db_path, error)) {
        return false;
    }

    cache_ = std::make_unique<core::CacheManager>(db_);
    outbox_ = std::make_unique<core::OutboxManager>(db_);
    outbox_->recoverInFlight();

    power_mode_ = core::powerModeFromString(db_.getSettingOr("power_mode", "realtime"));
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        auth_state_ = (opts_.api_id > 0 && isValidApiHash(opts_.api_hash)) ? "wait_phone" : "wait_api_credentials";
        auth_hint_.clear();
    }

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
        req["action_type"] = item.action_type;
        if (payload->contains("media_local_path")) {
            req["media_local_path"] = payload->getString("media_local_path");
        }
        if (payload->contains("duration_sec")) {
            req["duration_sec"] = payload->getInt("duration_sec", 0);
        }
        if (payload->contains("voice_waveform_json")) {
            req["voice_waveform_json"] = payload->getString("voice_waveform_json", "[]");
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
    } else if (item.action_type == "forward_msgs") {
        core::Json req = core::Json::object();
        req["@type"] = "forwardMessages";
        req["@extra"] = item.client_uuid;
        req["chat_id"] = item.chat_id;
        req["from_chat_id"] = payload->getInt("from_chat_id");
        req["msg_id"] = payload->getInt("msg_id");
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
        r["has_api_credentials"] = (opts_.api_id > 0 && !opts_.api_hash.empty());
        r["api_credentials_embedded"] = opts_.api_credentials_embedded;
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
        r["has_api_credentials"] = (opts_.api_id > 0 && !opts_.api_hash.empty());
        r["api_credentials_embedded"] = opts_.api_credentials_embedded;
        r["api_id"] = opts_.api_id;
        r["use_test_dc"] = opts_.use_test_dc;
        return r;
    }

    if (method == "auth.set_api_credentials") {
        if (opts_.api_credentials_embedded) {
            return makeError("EMBEDDED_CREDENTIALS", "Este build ja possui API ID/Hash embutidos.");
        }
        std::int64_t parsed_id = 0;
        const auto& id_val = params.get("api_id");
        if (id_val.isInt() || id_val.isNumber()) {
            parsed_id = id_val.asInt();
        } else if (id_val.isString()) {
            std::string id_str = trimAscii(id_val.asString());
            if (!id_str.empty()) {
                char* endp = nullptr;
                long long v = std::strtoll(id_str.c_str(), &endp, 10);
                if (endp && *endp == '\0') parsed_id = static_cast<std::int64_t>(v);
            }
        }
        std::string api_hash = trimAscii(params.getString("api_hash"));
        bool use_test_dc = params.getBool("use_test_dc", false);
        if (parsed_id <= 0 || parsed_id > 2147483647LL || !isValidApiHash(api_hash)) {
            return makeError("INVALID_API_CREDENTIALS",
                             "Informe um API ID numerico valido e um API Hash (16..64 caracteres) de my.telegram.org.");
        }
        if (!saveRuntimeApiCredentials(static_cast<int>(parsed_id), api_hash, use_test_dc)) {
            return makeError("STORAGE_ERROR", "Nao foi possivel gravar telegram_api.json.");
        }
        opts_.api_id = static_cast<int>(parsed_id);
        opts_.api_hash = api_hash;
        opts_.use_test_dc = use_test_dc;

        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "configureApiCredentials";
            req["api_id"] = opts_.api_id;
            req["api_hash"] = opts_.api_hash;
            req["use_test_dc"] = opts_.use_test_dc;
            tg_->send(req);
        }

        core::Json r = core::Json::object();
        r["saved"] = true;
        r["api_id"] = opts_.api_id;
        r["use_test_dc"] = opts_.use_test_dc;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            r["state"] = auth_state_;
        }
        return r;
    }

    if (method == "auth.clear_api_credentials") {
        if (opts_.api_credentials_embedded) {
            return makeError("EMBEDDED_CREDENTIALS", "As credenciais da API estao fixas neste build.");
        }
        if (!api_config_path_.empty()) {
            std::error_code ec;
            std::filesystem::remove(api_config_path_, ec);
        }
        opts_.api_id = 0;
        opts_.api_hash.clear();
        opts_.use_test_dc = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            auth_state_ = "wait_api_credentials";
            auth_hint_.clear();
        }
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "configureApiCredentials";
            req["api_id"] = 0;
            req["api_hash"] = "";
            req["use_test_dc"] = false;
            tg_->send(req);
        }
        core::Json ev = core::Json::object();
        ev["state"] = "wait_api_credentials";
        ev["has_api_credentials"] = false;
        ev["api_credentials_embedded"] = false;
        ev["api_id"] = 0;
        ev["use_test_dc"] = false;
        ipc_.broadcastEvent("auth.state_changed", ev);

        core::Json r = core::Json::object();
        r["cleared"] = true;
        r["state"] = "wait_api_credentials";
        return r;
    }

    if (method == "auth.set_phone") {
        std::string phone = trimAscii(params.getString("phone"));
        if (phone.empty()) return makeError("INVALID_PHONE", "Informe o numero de telefone com DDI.");
        if (opts_.api_id <= 0 || opts_.api_hash.empty()) {
            return makeError("MISSING_API_CREDENTIALS", "Configure o API ID e API Hash antes de informar o telefone.");
        }
        core::Json req = core::Json::object();
        req["@type"] = "setAuthenticationPhoneNumber";
        req["phone_number"] = phone;
        req["@extra"] = "auth:set_phone";
        if (tg_) tg_->send(req);
        core::Json r = core::Json::object();
        r["submitted"] = true;
        return r;
    }

    if (method == "auth.check_code") {
        std::string code = trimAscii(params.getString("code"));
        if (code.empty()) return makeError("INVALID_CODE", "Informe o codigo de verificacao.");
        core::Json req = core::Json::object();
        req["@type"] = "checkAuthenticationCode";
        req["code"] = code;
        req["@extra"] = "auth:check_code";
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
        req["@extra"] = "auth:check_password";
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
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "toggleChatIsPinned";
            req["chat_id"] = cid;
            req["is_pinned"] = pinned;
            tg_->send(req);
        }
        if (auto ch = db_.getChat(cid)) ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        return core::Json::object();
    }

    if (method == "chats.mute") {
        std::int64_t cid = params.getInt("chat_id");
        bool muted = params.getBool("muted", true);
        db_.setChatMuted(cid, muted);
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "setChatNotificationSettings";
            req["chat_id"] = cid;
            req["muted"] = muted;
            tg_->send(req);
        }
        if (auto ch = db_.getChat(cid)) ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        return core::Json::object();
    }

    if (method == "chats.mark_read" || method == "messages.mark_read") {
        std::int64_t cid = params.getInt("chat_id");
        auto ch = db_.getChat(cid);
        std::int64_t max_id = params.getInt("max_msg_id", ch ? ch->last_msg_id : 0);
        db_.markChatRead(cid, max_id);
        if (tg_ && max_id > 0) {
            core::Json req = core::Json::object();
            req["@type"] = "viewMessages";
            req["chat_id"] = cid;
            req["msg_id"] = max_id;
            req["force_read"] = true;
            tg_->send(req);
        }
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
        if (tg_ && params.getBool("sync_remote", true)) {
            core::Json req = core::Json::object();
            req["@type"] = "getChatHistory";
            req["chat_id"] = cid;
            req["from_message_id"] = before_id;
            req["offset"] = 0;
            req["limit"] = limit;
            req["only_local"] = false;
            tg_->send(req);
        }
        core::Json r = core::Json::object();
        r["messages"] = std::move(arr);
        return r;
    }

    if (method == "messages.send" || method == "hub.quick_reply" || method == "voice.send_wav") {
        std::int64_t cid = params.getInt("chat_id");
        if (cid == 0) return makeError("INVALID_CHAT", "chat_id obrigatorio.");
        ensureChatExistsForMessage(cid);

        std::string raw_text = params.getString("text");
        std::string wav_path = params.getString("wav_path");
        std::string req_media = params.getString("media_local_path");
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
        } else if (!req_media.empty()) {
            action_type = "send_media";
            std::string src_path = req_media;
            if (src_path.compare(0, 7, "file://") == 0) {
                src_path = src_path.substr(7);
            }
            ctype = detectContentTypeForPath(src_path);
            std::string ext;
            auto dot = src_path.find_last_of('.');
            auto slash = src_path.find_last_of('/');
            if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
                ext = src_path.substr(dot);
            }
            std::error_code ec;
            std::string files_dir = opts_.data_dir + "/files";
            std::filesystem::create_directories(files_dir, ec);
            std::string staged_path = files_dir + "/out_" + uuid + ext;
            std::ifstream in(src_path, std::ios::binary);
            if (in.is_open()) {
                std::ofstream out(staged_path, std::ios::binary | std::ios::trunc);
                if (out.is_open()) {
                    out << in.rdbuf();
                    out.flush();
                    if (out.good()) {
                        media_path = staged_path;
                        std::fprintf(stderr, "[estagigramd] staged media %s -> %s\n",
                                     src_path.c_str(), staged_path.c_str());
                    } else {
                        media_path = src_path;
                    }
                } else {
                    media_path = src_path;
                }
            } else {
                std::fprintf(stderr, "[estagigramd] failed to open media source: %s\n", src_path.c_str());
                media_path = src_path;
            }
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
            ch->last_msg_preview = (ctype == core::ContentType::Voice) ? "[Mensagem de voz]"
                : (!media_path.empty() && fmt.text_plain.empty() ? "[Midia]" : fmt.text_plain);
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
        if (duration > 0) payload["duration_sec"] = duration;
        if (waveform != "[]") payload["voice_waveform_json"] = waveform;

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
        ensureChatExistsForMessage(to_cid);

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
        if (from_cid != 0 && msg_id > 0) {
            oi.action_type = "forward_msgs";
            core::Json pl = core::Json::object();
            pl["from_chat_id"] = from_cid;
            pl["msg_id"] = msg_id;
            oi.payload_json = pl.dump();
        } else {
            oi.action_type = "send_text";
            core::Json pl = core::Json::object();
            pl["text_plain"] = fwd.text_plain;
            pl["entities_json"] = fwd.entities_json;
            oi.payload_json = pl.dump();
        }
        outbox_->enqueue(oi);
        drainOutboxOnce();

        core::Json r = core::Json::object();
        r["local_msg_id"] = fwd.msg_id;
        return r;
    }

    if (method == "media.download") {
        std::int64_t fid = params.getInt("file_id", 0);
        int prio = static_cast<int>(params.getInt("priority", 16));
        if (fid <= 0) {
            return makeError("INVALID_FILE_ID", "file_id obrigatorio para download.");
        }
        if (tg_) {
            core::Json req = core::Json::object();
            req["@type"] = "downloadFile";
            req["file_id"] = fid;
            req["priority"] = prio;
            tg_->send(req);
        }
        core::Json r = core::Json::object();
        r["requested"] = true;
        r["file_id"] = fid;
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
        if (tg_ && p.is_enabled) {
            core::Json req = core::Json::object();
            req["@type"] = "addProxy";
            req["server"] = p.server;
            req["port"] = p.port;
            req["proxy_type"] = p.proxy_type;
            req["username"] = p.username;
            req["secret_or_password"] = p.secret_or_password;
            req["is_enabled"] = true;
            tg_->send(req);
        }
        return core::Json::object();
    }

    if (method == "proxy.enable") {
        std::int64_t pid = params.getInt("proxy_id", 0);
        if (pid <= 0) {
            db_.disableAllProxies();
            if (tg_) {
                core::Json req = core::Json::object();
                req["@type"] = "disableProxy";
                tg_->send(req);
            }
        } else {
            db_.enableProxy(pid);
            if (tg_) {
                for (const auto& p : db_.listProxies()) {
                    if (p.proxy_id == pid) {
                        core::Json req = core::Json::object();
                        req["@type"] = "addProxy";
                        req["server"] = p.server;
                        req["port"] = p.port;
                        req["proxy_type"] = p.proxy_type;
                        req["username"] = p.username;
                        req["secret_or_password"] = p.secret_or_password;
                        req["is_enabled"] = true;
                        tg_->send(req);
                        break;
                    }
                }
            }
        }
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

    auto parseNormalizedMessage = [&](const core::Json& j) -> core::Message {
        core::Message m;
        m.chat_id = j.getInt("chat_id");
        m.msg_id = j.getInt("msg_id");
        m.client_uuid = j.getString("client_uuid");
        m.sender_id = j.getInt("sender_id");
        m.sender_name = j.getString("sender_name");
        m.is_outgoing = j.getBool("is_outgoing", false);
        m.content_type = core::contentTypeFromString(j.getString("content_type", "text"));
        m.text_plain = j.getString("text_plain");
        m.entities_json = j.getString("entities_json", "[]");
        if (m.entities_json.empty()) m.entities_json = "[]";
        m.reply_to_msg_id = j.getInt("reply_to_msg_id", 0);
        m.reply_preview_text = j.getString("reply_preview_text");
        m.forward_from_name = j.getString("forward_from_name");
        m.is_edited = j.getBool("is_edited", false);
        m.send_state = core::sendStateFromString(j.getString("send_state", "sent"));
        m.media_file_id = j.getInt("media_file_id", 0);
        m.media_local_path = j.getString("media_local_path");
        m.media_thumb_path = j.getString("media_thumb_path");
        m.media_mime = j.getString("media_mime");
        m.media_file_name = j.getString("media_file_name");
        m.media_size_bytes = j.getInt("media_size_bytes", 0);
        m.media_duration_sec = static_cast<int>(j.getInt("media_duration_sec", 0));
        m.media_width = static_cast<int>(j.getInt("media_width", 0));
        m.media_height = static_cast<int>(j.getInt("media_height", 0));
        m.voice_waveform_json = j.getString("voice_waveform_json", "[]");
        if (m.voice_waveform_json.empty()) m.voice_waveform_json = "[]";
        m.web_preview_url = j.getString("web_preview_url");
        m.web_preview_title = j.getString("web_preview_title");
        m.web_preview_desc = j.getString("web_preview_desc");
        m.created_at = j.getInt("created_at", static_cast<std::int64_t>(std::time(nullptr)));
        m.edited_at = j.getInt("edited_at", 0);
        if (m.content_type == core::ContentType::Unsupported && m.text_plain.empty()) {
            m.text_plain = core::EntityFormatter::unsupportedFallbackText();
        }
        return m;
    };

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
            ev["has_api_credentials"] = (opts_.api_id > 0 && !opts_.api_hash.empty());
            ev["api_credentials_embedded"] = opts_.api_credentials_embedded;
            ev["api_id"] = opts_.api_id;
            ev["use_test_dc"] = opts_.use_test_dc;
            ipc_.broadcastEvent("auth.state_changed", ev);
        }
        return;
    }

    if (type == "updateUser") {
        core::User usr;
        usr.user_id = u.getInt("user_id");
        usr.first_name = u.getString("first_name");
        usr.last_name = u.getString("last_name");
        usr.username = u.getString("username");
        usr.phone = u.getString("phone");
        usr.is_contact = u.getBool("is_contact", false);
        usr.is_bot = u.getBool("is_bot", false);
        if (usr.user_id != 0) db_.upsertUser(usr);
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

    if (type == "updateChatFoldersList") {
        for (const auto& jf : u.get("folders").asArray()) {
            core::ChatFolder f;
            f.folder_id = jf.getInt("folder_id");
            f.title = jf.getString("title");
            f.sort_index = static_cast<int>(jf.getInt("sort_index", 0));
            if (f.folder_id > 0) db_.upsertFolder(f);
        }
        ipc_.broadcastEvent("folders.updated", u);
        return;
    }

    if (type == "updateChatFolderMembership") {
        db_.addChatToFolder(u.getInt("folder_id"), u.getInt("chat_id"));
        return;
    }

    if (type == "updateNewChat") {
        core::Chat c;
        if (auto existing = db_.getChat(u.getInt("chat_id"))) {
            c = *existing;
        }
        c.chat_id = u.getInt("chat_id");
        c.chat_type = u.getString("chat_type", c.chat_type.empty() ? "private" : c.chat_type);
        c.title = u.getString("title", c.title);
        if (u.contains("username") && !u.getString("username").empty()) c.username = u.getString("username");
        c.is_pinned = u.getBool("is_pinned", c.is_pinned);
        c.is_muted = u.getBool("is_muted", c.is_muted);
        c.unread_count = static_cast<int>(u.getInt("unread_count", c.unread_count));
        if (u.contains("last_msg_id")) c.last_msg_id = u.getInt("last_msg_id", c.last_msg_id);
        if (u.contains("last_msg_preview")) c.last_msg_preview = u.getString("last_msg_preview");
        if (u.contains("last_msg_sender")) c.last_msg_sender = u.getString("last_msg_sender");
        if (u.contains("last_msg_date")) c.last_msg_date = u.getInt("last_msg_date", c.last_msg_date);
        if (u.contains("last_msg_is_out")) c.last_msg_is_out = u.getBool("last_msg_is_out", false);
        if (u.contains("last_msg_send_state")) c.last_msg_send_state = core::sendStateFromString(u.getString("last_msg_send_state", "sent"));
        if (u.contains("read_inbox_max_id")) c.read_inbox_max_id = std::max(c.read_inbox_max_id, u.getInt("read_inbox_max_id", 0));
        if (u.contains("read_outbox_max_id")) c.read_outbox_max_id = std::max(c.read_outbox_max_id, u.getInt("read_outbox_max_id", 0));
        if (u.contains("sort_order")) c.sort_order = u.getInt("sort_order", c.sort_order);
        db_.upsertChat(c);
        for (const auto& fid : u.get("folder_ids").asArray()) {
            db_.addChatToFolder(fid.asInt(), c.chat_id);
        }
        syncChatToHub(c, false);
        ipc_.broadcastEvent("chat.updated", chatToJson(c));
        return;
    }

    if (type == "updateChatPatch") {
        std::int64_t cid = u.getInt("chat_id");
        if (cid == 0) return;
        core::Chat c;
        if (auto existing = db_.getChat(cid)) {
            c = *existing;
        } else {
            c.chat_id = cid;
            c.chat_type = (cid < 0) ? "supergroup" : "private";
            c.title = "Conversa " + std::to_string(cid);
        }
        if (u.contains("title")) c.title = u.getString("title");
        if (u.contains("is_pinned")) c.is_pinned = u.getBool("is_pinned", c.is_pinned);
        if (u.contains("is_muted")) c.is_muted = u.getBool("is_muted", c.is_muted);
        if (u.contains("sort_order")) c.sort_order = u.getInt("sort_order", c.sort_order);
        if (u.contains("last_msg_id")) c.last_msg_id = u.getInt("last_msg_id", c.last_msg_id);
        if (u.contains("last_msg_preview")) c.last_msg_preview = u.getString("last_msg_preview");
        if (u.contains("last_msg_sender")) c.last_msg_sender = u.getString("last_msg_sender");
        if (u.contains("last_msg_date")) c.last_msg_date = u.getInt("last_msg_date", c.last_msg_date);
        if (u.contains("last_msg_is_out")) c.last_msg_is_out = u.getBool("last_msg_is_out", c.last_msg_is_out);
        if (u.contains("last_msg_send_state")) c.last_msg_send_state = core::sendStateFromString(u.getString("last_msg_send_state", "sent"));
        db_.upsertChat(c);
        syncChatToHub(c, false);
        ipc_.broadcastEvent("chat.updated", chatToJson(c));
        return;
    }

    if (type == "updateChatReadInbox") {
        std::int64_t cid = u.getInt("chat_id");
        if (auto ch = db_.getChat(cid)) {
            ch->read_inbox_max_id = std::max(ch->read_inbox_max_id, u.getInt("last_read_inbox_message_id"));
            ch->unread_count = static_cast<int>(u.getInt("unread_count", 0));
            db_.upsertChat(*ch);
            syncChatToHub(*ch, false);
            ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
        }
        return;
    }

    if (type == "updateNewMessage") {
        core::Message m = parseNormalizedMessage(u);
        ensureChatExistsForMessage(m.chat_id);
        db_.upsertMessage(m);

        bool suppress_unread = u.getBool("suppress_unread_increment", false);
        if (!suppress_unread) {
            if (auto ch = db_.getChat(m.chat_id)) {
                bool is_newer = (m.msg_id > ch->last_msg_id);
                ch->last_msg_id = std::max(ch->last_msg_id, m.msg_id);
                if (!m.text_plain.empty()) {
                    ch->last_msg_preview = m.text_plain;
                } else if (m.content_type == core::ContentType::Photo) {
                    ch->last_msg_preview = "[Foto]";
                } else if (m.content_type == core::ContentType::Video) {
                    ch->last_msg_preview = "[Video]";
                } else if (m.content_type == core::ContentType::Voice) {
                    ch->last_msg_preview = "[Mensagem de voz]";
                } else if (m.content_type == core::ContentType::Document) {
                    ch->last_msg_preview = "[Documento: " + m.media_file_name + "]";
                }
                ch->last_msg_sender = m.sender_name;
                ch->last_msg_date = std::max(ch->last_msg_date, m.created_at);
                ch->last_msg_is_out = m.is_outgoing;
                if (!m.is_outgoing && is_newer) ch->unread_count += 1;
                db_.upsertChat(*ch);
                syncChatToHub(*ch, !m.is_outgoing && !ch->is_muted && is_newer);
                ipc_.broadcastEvent("chat.updated", chatToJson(*ch));
            }
            ipc_.broadcastEvent("message.added", messageToJson(m));
        }
        return;
    }

    if (type == "updateHistoryMessages") {
        std::int64_t cid = u.getInt("chat_id");
        if (cid == 0) return;
        ensureChatExistsForMessage(cid);
        const auto& raw_msgs = u.get("messages").asArray();
        core::Json arr = core::Json::array();
        // TDLib getChatHistory retorna da mais recente para a mais antiga; invertendo ficam cronologicas
        for (auto it = raw_msgs.rbegin(); it != raw_msgs.rend(); ++it) {
            core::Message m = parseNormalizedMessage(*it);
            db_.upsertMessage(m);
            arr.pushBack(messageToJson(m));
        }
        core::Json ev = core::Json::object();
        ev["chat_id"] = cid;
        ev["messages"] = std::move(arr);
        ipc_.broadcastEvent("messages.history_updated", ev);
        return;
    }

    if (type == "updateFileReady") {
        std::int64_t fid = u.getInt("file_id");
        std::string local_path = u.getString("local_path");
        std::int64_t sz = u.getInt("size_bytes", 0);
        if (fid <= 0 || local_path.empty()) return;

        std::error_code ec;
        if (sz <= 0 && std::filesystem::exists(local_path, ec)) {
            sz = static_cast<std::int64_t>(std::filesystem::file_size(local_path, ec));
        }

        std::string ext = fileExtLower(local_path);
        std::string converted_thumb;
        std::string final_media = local_path;
        std::string cache_kind = "media";

        if (ext == ".webp" && std::filesystem::exists(local_path, ec)) {
            std::string png_path = local_path + ".png";
            if (core::WebpCodec::convertWebpToPng(local_path, png_path)) {
                converted_thumb = png_path;
                cache_kind = "sticker";
            }
        } else if ((ext == ".ogg" || ext == ".oga") && std::filesystem::exists(local_path, ec)) {
            std::string wav_path = local_path + ".wav";
            if (core::OpusCodec::decodeOggOpusToWav(local_path, wav_path)) {
                final_media = wav_path;
                cache_kind = "voice";
            }
        }

        if (cache_) {
            core::MediaCacheEntry entry;
            entry.cache_key = "td_file_" + std::to_string(fid);
            entry.media_kind = cache_kind;
            entry.local_path = final_media;
            entry.size_bytes = sz;
            cache_->registerFile(entry);
        }

        std::vector<std::pair<std::int64_t, std::int64_t>> updated_keys;
        for (const auto& t : u.get("targets").asArray()) {
            std::int64_t cid = t.getInt("chat_id");
            std::int64_t mid = t.getInt("msg_id");
            std::string kind = t.getString("kind");
            if (cid == 0 || mid == 0) continue;
            if (kind == "thumb") {
                std::string tp = !converted_thumb.empty() ? converted_thumb : final_media;
                db_.updateMessageMediaPaths(cid, mid, "", tp);
            } else if (kind == "sticker") {
                db_.updateMessageMediaPaths(cid, mid, local_path, !converted_thumb.empty() ? converted_thumb : local_path);
            } else {
                db_.updateMessageMediaPaths(cid, mid, final_media, converted_thumb);
            }
            updated_keys.emplace_back(cid, mid);
        }

        for (const auto& m : db_.findMessagesByMediaFileId(fid)) {
            if (m.content_type == core::ContentType::Sticker) {
                db_.updateMessageMediaPaths(m.chat_id, m.msg_id, local_path,
                                            !converted_thumb.empty() ? converted_thumb : local_path);
            } else {
                db_.updateMessageMediaPaths(m.chat_id, m.msg_id, final_media, converted_thumb);
            }
            updated_keys.emplace_back(m.chat_id, m.msg_id);
        }

        std::sort(updated_keys.begin(), updated_keys.end());
        updated_keys.erase(std::unique(updated_keys.begin(), updated_keys.end()), updated_keys.end());
        for (const auto& kv : updated_keys) {
            if (auto msg_opt = db_.getMessage(kv.first, kv.second)) {
                ipc_.broadcastEvent("message.updated", messageToJson(*msg_opt));
            }
        }
        return;
    }

    if (type == "updateMessageSendSucceeded") {
        std::int64_t cid = u.getInt("chat_id");
        std::string uuid = u.getString("client_uuid");
        std::int64_t sid = u.getInt("msg_id");
        std::int64_t old_mid = u.getInt("old_msg_id", 0);
        if (old_mid > 0 && old_mid != sid) {
            db_.deleteMessages(cid, {old_mid});
            core::Json del = core::Json::object();
            del["chat_id"] = cid;
            core::Json ids = core::Json::array();
            ids.pushBack(old_mid);
            del["msg_ids"] = std::move(ids);
            ipc_.broadcastEvent("message.deleted", del);
        }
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

    if (type == "updateMessageSendFailed") {
        std::int64_t cid = u.getInt("chat_id");
        std::string uuid = u.getString("client_uuid");
        int code = static_cast<int>(u.getInt("error_code", 400));
        std::string emsg = u.getString("error_message", "SEND_FAILED");
        std::fprintf(stderr, "[estagigramd] updateMessageSendFailed chat=%lld uuid=%s code=%d msg=%s\n",
                     static_cast<long long>(cid), uuid.c_str(), code, emsg.c_str());
        if (!uuid.empty()) {
            db_.reconcileLocalMessage(cid, uuid, 0, core::SendState::Failed);
            if (outbox_) {
                core::OutboxItem dummy;
                dummy.client_uuid = uuid;
                outbox_->markAttemptFailed(dummy, static_cast<std::int64_t>(std::time(nullptr)), emsg);
            }
        }
        return;
    }

    if (type == "error") {
        int code = static_cast<int>(u.getInt("code"));
        std::string extra = u.getString("@extra");
        std::string msg = u.getString("message");
        int retry_after = static_cast<int>(u.getInt("retry_after_sec", 0));
        std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
        std::fprintf(stderr, "[estagigramd] TDLib error code=%d extra=%s msg=%s\n",
                     code, extra.c_str(), msg.c_str());

        bool is_auth_err = (extra.compare(0, 5, "auth:") == 0) ||
                           (msg.find("API_ID") != std::string::npos) ||
                           (msg.find("API_HASH") != std::string::npos) ||
                           (msg.find("PHONE_") != std::string::npos) ||
                           (msg.find("PASSWORD_") != std::string::npos);

        if (is_auth_err) {
            core::Json ev = core::Json::object();
            ev["code"] = code;
            ev["message"] = msg;
            if (retry_after > 0) ev["retry_after_sec"] = retry_after;
            ipc_.broadcastEvent("auth.error", ev);

            if ((msg.find("API_ID_INVALID") != std::string::npos ||
                 msg.find("API_HASH_INVALID") != std::string::npos) &&
                !opts_.api_credentials_embedded) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    auth_state_ = "wait_api_credentials";
                }
                core::Json st_ev = core::Json::object();
                st_ev["state"] = "wait_api_credentials";
                st_ev["has_api_credentials"] = (opts_.api_id > 0 && !opts_.api_hash.empty());
                st_ev["api_credentials_embedded"] = false;
                st_ev["api_id"] = opts_.api_id;
                st_ev["use_test_dc"] = opts_.use_test_dc;
                ipc_.broadcastEvent("auth.state_changed", st_ev);
            }
            return;
        }

        if (code == 420 && !extra.empty() && outbox_) {
            if (retry_after <= 0) retry_after = 5;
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
