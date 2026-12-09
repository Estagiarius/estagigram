/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace estagigram::core {

enum class AuthState {
    Uninitialized,
    WaitTdlibParameters,
    WaitPhoneNumber,
    WaitCode,
    WaitPassword,
    Ready,
    LoggingOut,
    Closed
};

enum class PowerMode {
    Realtime,
    Eco,
    OnDemand
};

enum class SendState {
    None,
    Sending,
    Sent,
    Read,
    Failed
};

enum class ContentType {
    Text,
    Photo,
    Document,
    Voice,
    Video,
    Sticker,
    Service,
    Unsupported
};

enum class EntityKind {
    Bold,
    Italic,
    Code,
    Pre,
    Url,
    TextUrl,
    Mention
};

struct TextEntity {
    EntityKind kind{EntityKind::Bold};
    std::size_t offset{0};
    std::size_t length{0};
    std::string url{};
};

struct ProxyConfig {
    std::int64_t proxy_id{0};
    std::string server{};
    int port{1080};
    std::string proxy_type{"socks5"}; // "socks5" | "mtproto"
    std::string username{};
    std::string secret_or_password{};
    bool is_enabled{false};
    int last_ping_ms{-1};
};

struct ChatFolder {
    std::int64_t folder_id{0};
    std::string title{};
    std::string icon_name{};
    int sort_index{0};
    bool include_contacts{true};
    bool include_non_contacts{true};
    bool include_groups{true};
    bool include_channels{true};
    bool include_bots{true};
    bool exclude_muted{false};
    bool exclude_read{false};
    bool exclude_archived{true};
};

struct User {
    std::int64_t user_id{0};
    std::string first_name{};
    std::string last_name{};
    std::string username{};
    std::string phone{};
    bool is_contact{false};
    bool is_bot{false};
    std::string avatar_local_path{};
    std::string status_text{};
};

struct Chat {
    std::int64_t chat_id{0};
    std::string chat_type{"private"}; // private | basic_group | supergroup | channel | secret
    std::string title{};
    std::string username{};
    std::string avatar_local_path{};
    bool is_pinned{false};
    bool is_archived{false};
    bool is_muted{false};
    int unread_count{0};
    std::int64_t last_msg_id{0};
    std::string last_msg_preview{};
    std::string last_msg_sender{};
    std::int64_t last_msg_date{0};
    bool last_msg_is_out{false};
    SendState last_msg_send_state{SendState::None};
    std::int64_t read_inbox_max_id{0};
    std::int64_t read_outbox_max_id{0};
    std::int64_t sort_order{0};
    std::string draft_text{};
};

struct Message {
    std::int64_t id{0};
    std::int64_t chat_id{0};
    std::int64_t msg_id{0};
    std::string client_uuid{};
    std::int64_t sender_id{0};
    std::string sender_name{};
    bool is_outgoing{false};
    ContentType content_type{ContentType::Text};
    std::string text_plain{};
    std::string entities_json{"[]"};
    std::int64_t reply_to_msg_id{0};
    std::string reply_preview_text{};
    std::string forward_from_name{};
    bool is_edited{false};
    SendState send_state{SendState::Sent};
    std::int64_t media_file_id{0};
    std::string media_local_path{};
    std::string media_thumb_path{};
    std::string media_mime{};
    std::string media_file_name{};
    std::int64_t media_size_bytes{0};
    int media_duration_sec{0};
    int media_width{0};
    int media_height{0};
    std::string voice_waveform_json{"[]"};
    std::string web_preview_url{};
    std::string web_preview_title{};
    std::string web_preview_desc{};
    std::string web_preview_thumb{};
    std::int64_t created_at{0};
    std::int64_t edited_at{0};
};

struct OutboxItem {
    std::int64_t queue_id{0};
    std::string client_uuid{};
    std::int64_t chat_id{0};
    std::string action_type{}; // send_text | send_media | send_voice | edit_text | delete_msgs | forward_msgs | mark_read
    std::string payload_json{"{}"};
    std::string status{"pending"}; // pending | in_flight | waiting_flood | failed
    int attempt_count{0};
    std::int64_t next_retry_at{0};
    std::string last_error{};
    std::int64_t created_at{0};
};

struct MediaCacheEntry {
    std::string cache_key{};
    std::int64_t chat_id{0};
    std::int64_t msg_id{0};
    std::string media_kind{}; // avatar | thumb | photo | sticker | voice | video | document
    std::string local_path{};
    std::int64_t size_bytes{0};
    bool is_pinned{false};
    std::int64_t last_accessed_at{0};
    std::int64_t created_at{0};
};

struct HubSyncEntry {
    std::int64_t chat_id{0};
    std::string hub_source_id{};
    std::string hub_sync_id{};
    std::int64_t last_msg_id{0};
    int unread_count{0};
    bool is_present_in_hub{true};
    std::int64_t updated_at{0};
};

struct ActiveFrameSummary {
    int total_unread{0};
    int private_unread{0};
    int group_unread{0};
    int channel_unread{0};
    std::string last_chat_title{};
    std::string last_preview{};
};

inline std::string sendStateToString(SendState s) {
    switch (s) {
        case SendState::Sending: return "sending";
        case SendState::Sent: return "sent";
        case SendState::Read: return "read";
        case SendState::Failed: return "failed";
        default: return "none";
    }
}

inline SendState sendStateFromString(const std::string& s) {
    if (s == "sending") return SendState::Sending;
    if (s == "sent") return SendState::Sent;
    if (s == "read") return SendState::Read;
    if (s == "failed") return SendState::Failed;
    return SendState::None;
}

inline std::string contentTypeToString(ContentType t) {
    switch (t) {
        case ContentType::Text: return "text";
        case ContentType::Photo: return "photo";
        case ContentType::Document: return "document";
        case ContentType::Voice: return "voice";
        case ContentType::Video: return "video";
        case ContentType::Sticker: return "sticker";
        case ContentType::Service: return "service";
        default: return "unsupported";
    }
}

inline ContentType contentTypeFromString(const std::string& s) {
    if (s == "text") return ContentType::Text;
    if (s == "photo") return ContentType::Photo;
    if (s == "document") return ContentType::Document;
    if (s == "voice") return ContentType::Voice;
    if (s == "video") return ContentType::Video;
    if (s == "sticker") return ContentType::Sticker;
    if (s == "service") return ContentType::Service;
    return ContentType::Unsupported;
}

inline std::string powerModeToString(PowerMode m) {
    switch (m) {
        case PowerMode::Realtime: return "realtime";
        case PowerMode::Eco: return "eco";
        case PowerMode::OnDemand: return "on_demand";
    }
    return "realtime";
}

inline PowerMode powerModeFromString(const std::string& s) {
    if (s == "eco") return PowerMode::Eco;
    if (s == "on_demand") return PowerMode::OnDemand;
    return PowerMode::Realtime;
}

} // namespace estagigram::core
