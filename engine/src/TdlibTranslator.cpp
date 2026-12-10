/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/TdlibTranslator.hpp"
#include "estagigram/core/EntityFormatter.hpp"
#include "estagigram/core/Types.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>

namespace estagigram::engine {
namespace {

std::int64_t parseInt64(const core::Json& v, std::int64_t def = 0) {
    if (v.isInt() || v.isNumber() || v.isBool()) {
        return v.asInt(def);
    }
    if (v.isString()) {
        const std::string& s = v.asString();
        if (s.empty()) return def;
        char* endp = nullptr;
        long long val = std::strtoll(s.c_str(), &endp, 10);
        if (endp && *endp == '\0') {
            return static_cast<std::int64_t>(val);
        }
    }
    return def;
}

std::int64_t getInt64Field(const core::Json& obj, const std::string& key, std::int64_t def = 0) {
    return parseInt64(obj.get(key), def);
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string fileExtensionLower(const std::string& path) {
    auto slash = path.find_last_of('/');
    auto dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return {};
    }
    return toLowerAscii(path.substr(dot));
}

// Converte indice de byte UTF-8 para unidade UTF-16 (exigido pela TDLib)
std::size_t utf8ByteToUtf16Offset(const std::string& s, std::size_t byte_off) {
    std::size_t limit = std::min(byte_off, s.size());
    std::size_t u16 = 0;
    for (std::size_t i = 0; i < limit;) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t char_len = 1;
        if ((c & 0x80) == 0) char_len = 1;
        else if ((c & 0xE0) == 0xC0) char_len = 2;
        else if ((c & 0xF0) == 0xE0) char_len = 3;
        else if ((c & 0xF8) == 0xF0) char_len = 4;
        u16 += (char_len == 4) ? 2 : 1;
        i += char_len;
    }
    return u16;
}

// Converte indice UTF-16 (TDLib) para offset de byte UTF-8
std::size_t utf16ToUtf8ByteOffset(const std::string& s, std::size_t u16_target) {
    std::size_t u16 = 0;
    std::size_t i = 0;
    while (i < s.size() && u16 < u16_target) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t char_len = 1;
        if ((c & 0x80) == 0) char_len = 1;
        else if ((c & 0xE0) == 0xC0) char_len = 2;
        else if ((c & 0xF0) == 0xE0) char_len = 3;
        else if ((c & 0xF8) == 0xF0) char_len = 4;
        if (i + char_len > s.size()) {
            i = s.size();
            break;
        }
        std::size_t step_u16 = (char_len == 4) ? 2 : 1;
        u16 += step_u16;
        i += char_len;
    }
    return i;
}

std::string base64Encode(const std::vector<unsigned char>& in) {
    static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        unsigned int b0 = in[i];
        unsigned int b1 = (i + 1 < in.size()) ? in[i + 1] : 0;
        unsigned int b2 = (i + 2 < in.size()) ? in[i + 2] : 0;
        unsigned int triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kTbl[(triple >> 18) & 0x3F]);
        out.push_back(kTbl[(triple >> 12) & 0x3F]);
        out.push_back((i + 1 < in.size()) ? kTbl[(triple >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < in.size()) ? kTbl[triple & 0x3F] : '=');
    }
    return out;
}

std::vector<unsigned char> base64Decode(const std::string& in) {
    auto val = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::vector<unsigned char> out;
    unsigned int buf = 0;
    int bits = 0;
    for (unsigned char c : in) {
        if (c == '=') break;
        int v = val(c);
        if (v < 0) continue;
        buf = (buf << 6) | static_cast<unsigned int>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((buf >> bits) & 0xFF));
        }
    }
    return out;
}

// Empacota barras [0..31] em 5-bits por amostra (padrao TDLib voiceNote.waveform)
std::string encodeWaveformToBase64(const std::string& waveform_json) {
    auto parsed = core::Json::parse(waveform_json);
    if (!parsed || !parsed->isArray() || parsed->asArray().empty()) return {};
    const auto& arr = parsed->asArray();
    std::size_t n = std::min<std::size_t>(arr.size(), 64);
    std::vector<unsigned char> bytes((n * 5 + 7) / 8, 0);
    std::size_t bit_pos = 0;
    for (std::size_t i = 0; i < n; ++i) {
        unsigned int sample = static_cast<unsigned int>(std::clamp<std::int64_t>(arr[i].asInt(), 0, 31));
        for (int b = 0; b < 5; ++b) {
            if ((sample >> b) & 1U) {
                bytes[bit_pos / 8] |= static_cast<unsigned char>(1U << (bit_pos % 8));
            }
            ++bit_pos;
        }
    }
    return base64Encode(bytes);
}

std::string decodeWaveformFromBase64(const std::string& b64) {
    if (b64.empty()) return "[]";
    auto bytes = base64Decode(b64);
    if (bytes.empty()) return "[]";
    std::size_t total_bits = bytes.size() * 8;
    std::size_t sample_count = total_bits / 5;
    if (sample_count == 0) return "[]";
    std::vector<int> samples(sample_count, 0);
    for (std::size_t i = 0; i < sample_count; ++i) {
        int val = 0;
        for (int b = 0; b < 5; ++b) {
            std::size_t bp = i * 5 + static_cast<std::size_t>(b);
            if ((bytes[bp / 8] >> (bp % 8)) & 1U) {
                val |= (1 << b);
            }
        }
        samples[i] = val;
    }
    core::Json arr = core::Json::array();
    const std::size_t out_bars = 32;
    for (std::size_t i = 0; i < out_bars; ++i) {
        std::size_t src = (i * sample_count) / out_bars;
        arr.pushBack(samples[std::min(src, sample_count - 1)]);
    }
    return arr.dump();
}

std::string extractUsernameObj(const core::Json& obj) {
    if (obj.contains("usernames")) {
        const auto& un = obj.get("usernames");
        std::string ed = un.getString("editable_username");
        if (!ed.empty()) return ed;
        const auto& act = un.get("active_usernames").asArray();
        if (!act.empty() && act[0].isString()) return act[0].asString();
    }
    return obj.getString("username");
}

void parseTdFormattedText(const core::Json& fmt, std::string& out_plain, std::string& out_entities_json) {
    out_plain = fmt.getString("text");
    std::vector<core::TextEntity> entities;
    const auto& arr = fmt.get("entities").asArray();
    for (const auto& te : arr) {
        std::size_t u16_off = static_cast<std::size_t>(std::max<std::int64_t>(0, te.getInt("offset")));
        std::size_t u16_len = static_cast<std::size_t>(std::max<std::int64_t>(0, te.getInt("length")));
        if (u16_len == 0) continue;
        std::size_t b_start = utf16ToUtf8ByteOffset(out_plain, u16_off);
        std::size_t b_end = utf16ToUtf8ByteOffset(out_plain, u16_off + u16_len);
        if (b_end <= b_start) continue;

        const auto& t = te.get("type");
        std::string tt = t.getString("@type");
        core::TextEntity e;
        e.offset = b_start;
        e.length = b_end - b_start;
        if (tt == "textEntityTypeBold") e.kind = core::EntityKind::Bold;
        else if (tt == "textEntityTypeItalic") e.kind = core::EntityKind::Italic;
        else if (tt == "textEntityTypeCode") e.kind = core::EntityKind::Code;
        else if (tt == "textEntityTypePre" || tt == "textEntityTypePreCode") e.kind = core::EntityKind::Pre;
        else if (tt == "textEntityTypeUrl") e.kind = core::EntityKind::Url;
        else if (tt == "textEntityTypeTextUrl") {
            e.kind = core::EntityKind::TextUrl;
            e.url = t.getString("url");
        } else if (tt == "textEntityTypeMention" || tt == "textEntityTypeMentionName") {
            e.kind = core::EntityKind::Mention;
        } else {
            continue;
        }
        entities.push_back(std::move(e));
    }
    out_entities_json = core::EntityFormatter::serializeEntitiesJson(entities);
}

std::string buildPreviewText(const core::Json& msg_json) {
    std::string ct = msg_json.getString("content_type", "text");
    std::string txt = msg_json.getString("text_plain");
    if (ct == "photo") return txt.empty() ? "[Foto]" : ("[Foto] " + txt);
    if (ct == "video") return txt.empty() ? "[Video]" : ("[Video] " + txt);
    if (ct == "voice") return "[Mensagem de voz]";
    if (ct == "document") {
        std::string fn = msg_json.getString("media_file_name");
        return fn.empty() ? "[Documento]" : ("[Documento: " + fn + "]");
    }
    if (ct == "sticker") return txt.empty() ? "[Figurinha]" : ("[Figurinha " + txt + "]");
    return txt;
}

} // namespace

void TdlibTranslator::setConfig(const BackendConfig& cfg) {
    cfg_ = cfg;
}

bool TdlibTranslator::hasValidApiCredentials() const {
    return cfg_.api_id > 0 && !cfg_.api_hash.empty();
}

int TdlibTranslator::extractFloodWaitSeconds(const std::string& message) {
    auto parseAfter = [&](const std::string& prefix) -> int {
        auto pos = message.find(prefix);
        if (pos == std::string::npos) return 0;
        pos += prefix.size();
        int val = std::atoi(message.c_str() + pos);
        return val > 0 ? val : 0;
    };
    if (int v = parseAfter("FLOOD_WAIT_")) return v;
    if (int v = parseAfter("retry after ")) return v;
    return 0;
}

core::Json TdlibTranslator::buildSetTdlibParameters() const {
    core::Json p = core::Json::object();
    p["@type"] = "setTdlibParameters";
    p["use_test_dc"] = cfg_.use_test_dc;
    p["database_directory"] = cfg_.data_dir + "/tdlib_db";
    p["files_directory"] = cfg_.files_dir;
    p["database_encryption_key"] = "";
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
    p["@extra"] = "auth:set_tdlib_params";
    return p;
}

core::Json TdlibTranslator::buildFormattedText(const std::string& text_plain, const std::string& entities_json) const {
    core::Json ft = core::Json::object();
    ft["@type"] = "formattedText";
    ft["text"] = text_plain;

    core::Json arr = core::Json::array();
    auto entities = core::EntityFormatter::deserializeEntitiesJson(entities_json);
    for (const auto& e : entities) {
        if (e.offset >= text_plain.size() || e.length == 0) continue;
        std::size_t end = std::min(text_plain.size(), e.offset + e.length);
        std::size_t u16_off = utf8ByteToUtf16Offset(text_plain, e.offset);
        std::size_t u16_end = utf8ByteToUtf16Offset(text_plain, end);
        if (u16_end <= u16_off) continue;

        core::Json te = core::Json::object();
        te["@type"] = "textEntity";
        te["offset"] = static_cast<std::int64_t>(u16_off);
        te["length"] = static_cast<std::int64_t>(u16_end - u16_off);
        core::Json type_obj = core::Json::object();
        switch (e.kind) {
            case core::EntityKind::Bold: type_obj["@type"] = "textEntityTypeBold"; break;
            case core::EntityKind::Italic: type_obj["@type"] = "textEntityTypeItalic"; break;
            case core::EntityKind::Code: type_obj["@type"] = "textEntityTypeCode"; break;
            case core::EntityKind::Pre: type_obj["@type"] = "textEntityTypePre"; break;
            case core::EntityKind::Url: type_obj["@type"] = "textEntityTypeUrl"; break;
            case core::EntityKind::TextUrl:
                type_obj["@type"] = "textEntityTypeTextUrl";
                type_obj["url"] = e.url;
                break;
            case core::EntityKind::Mention: type_obj["@type"] = "textEntityTypeMention"; break;
        }
        te["type"] = std::move(type_obj);
        arr.pushBack(std::move(te));
    }
    ft["entities"] = std::move(arr);
    return ft;
}

std::vector<core::Json> TdlibTranslator::translateOutgoing(const core::Json& req) {
    std::vector<core::Json> out;
    std::string type = req.getString("@type");

    if (type == "configureApiCredentials") {
        cfg_.api_id = static_cast<int>(getInt64Field(req, "api_id", cfg_.api_id));
        cfg_.api_hash = req.getString("api_hash", cfg_.api_hash);
        if (req.contains("use_test_dc")) {
            cfg_.use_test_dc = req.getBool("use_test_dc", cfg_.use_test_dc);
        }
        if (waiting_tdlib_params_ && hasValidApiCredentials()) {
            out.push_back(buildSetTdlibParameters());
        }
        return out;
    }

    if (type == "setTdlibParameters") {
        if (req.contains("api_id")) cfg_.api_id = static_cast<int>(getInt64Field(req, "api_id"));
        if (req.contains("api_hash")) cfg_.api_hash = req.getString("api_hash");
        if (req.contains("use_test_dc")) cfg_.use_test_dc = req.getBool("use_test_dc", cfg_.use_test_dc);
        if (!hasValidApiCredentials()) {
            waiting_tdlib_params_ = true;
            return out;
        }
        out.push_back(buildSetTdlibParameters());
        return out;
    }

    if (type == "setAuthenticationPhoneNumber") {
        core::Json td = core::Json::object();
        td["@type"] = "setAuthenticationPhoneNumber";
        td["phone_number"] = req.getString("phone_number");
        core::Json settings = core::Json::object();
        settings["@type"] = "phoneNumberAuthenticationSettings";
        settings["allow_flash_call"] = false;
        settings["allow_missed_call"] = false;
        settings["is_current_phone_number"] = false;
        settings["has_unknown_phone_number"] = false;
        settings["allow_sms_retriever_api"] = false;
        td["settings"] = std::move(settings);
        td["@extra"] = req.contains("@extra") ? req.get("@extra") : core::Json("auth:set_phone");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "checkAuthenticationCode") {
        core::Json td = core::Json::object();
        td["@type"] = "checkAuthenticationCode";
        td["code"] = req.getString("code");
        td["@extra"] = req.contains("@extra") ? req.get("@extra") : core::Json("auth:check_code");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "checkAuthenticationPassword") {
        core::Json td = core::Json::object();
        td["@type"] = "checkAuthenticationPassword";
        td["password"] = req.getString("password");
        td["@extra"] = req.contains("@extra") ? req.get("@extra") : core::Json("auth:check_password");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "sendMessage" && !req.contains("input_message_content")) {
        core::Json td = core::Json::object();
        td["@type"] = "sendMessage";
        td["chat_id"] = getInt64Field(req, "chat_id");
        std::string extra = req.getString("@extra");
        if (extra.empty()) extra = req.getString("client_uuid");
        if (!extra.empty()) td["@extra"] = extra;

        std::int64_t reply_id = getInt64Field(req, "reply_to_msg_id");
        if (reply_id > 0) {
            core::Json rt = core::Json::object();
            rt["@type"] = "inputMessageReplyToMessage";
            rt["message_id"] = reply_id;
            td["reply_to"] = std::move(rt);
        }

        std::string text_plain = req.getString("text_plain");
        std::string ent_json = req.getString("entities_json", "[]");
        std::string media_path = req.getString("media_local_path");
        std::string action = req.getString("action_type");

        if (action == "send_voice" && !media_path.empty()) {
            core::Json f = core::Json::object();
            f["@type"] = "inputFileLocal";
            f["path"] = media_path;

            core::Json vn = core::Json::object();
            vn["@type"] = "inputVoiceNote";
            vn["voice_note"] = std::move(f);
            vn["duration"] = static_cast<int>(getInt64Field(req, "duration_sec", 0));
            std::string wf_b64 = encodeWaveformToBase64(req.getString("voice_waveform_json", "[]"));
            if (!wf_b64.empty()) vn["waveform"] = wf_b64;

            core::Json ic = core::Json::object();
            ic["@type"] = "inputMessageVoiceNote";
            ic["voice_note"] = std::move(vn);
            ic["caption"] = buildFormattedText(text_plain, ent_json);
            td["input_message_content"] = std::move(ic);
        } else if (!media_path.empty()) {
            std::string ext = fileExtensionLower(media_path);
            core::Json f = core::Json::object();
            f["@type"] = "inputFileLocal";
            f["path"] = media_path;

            core::Json ic = core::Json::object();
            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png") {
                core::Json ip = core::Json::object();
                ip["@type"] = "inputPhoto";
                ip["photo"] = std::move(f);
                ip["width"] = 0;
                ip["height"] = 0;
                ic["@type"] = "inputMessagePhoto";
                ic["photo"] = std::move(ip);
                ic["caption"] = buildFormattedText(text_plain, ent_json);
            } else if (ext == ".mp4" || ext == ".mov" || ext == ".mkv") {
                core::Json iv = core::Json::object();
                iv["@type"] = "inputVideo";
                iv["video"] = std::move(f);
                iv["duration"] = static_cast<int>(getInt64Field(req, "duration_sec", 0));
                iv["supports_streaming"] = true;
                ic["@type"] = "inputMessageVideo";
                ic["video"] = std::move(iv);
                ic["caption"] = buildFormattedText(text_plain, ent_json);
            } else {
                core::Json idoc = core::Json::object();
                idoc["@type"] = "inputDocument";
                idoc["document"] = std::move(f);
                ic["@type"] = "inputMessageDocument";
                ic["document"] = std::move(idoc);
                ic["caption"] = buildFormattedText(text_plain, ent_json);
            }
            td["input_message_content"] = std::move(ic);
        } else {
            core::Json ic = core::Json::object();
            ic["@type"] = "inputMessageText";
            ic["text"] = buildFormattedText(text_plain, ent_json);
            ic["clear_draft"] = true;
            td["input_message_content"] = std::move(ic);
        }

        out.push_back(std::move(td));
        return out;
    }

    if (type == "editMessageText" && !req.contains("input_message_content")) {
        core::Json td = core::Json::object();
        td["@type"] = "editMessageText";
        td["chat_id"] = getInt64Field(req, "chat_id");
        std::int64_t mid = req.contains("message_id") ? getInt64Field(req, "message_id") : getInt64Field(req, "msg_id");
        td["message_id"] = mid;
        core::Json ic = core::Json::object();
        ic["@type"] = "inputMessageText";
        ic["text"] = buildFormattedText(req.getString("text_plain"), req.getString("entities_json", "[]"));
        td["input_message_content"] = std::move(ic);
        if (req.contains("@extra")) td["@extra"] = req.get("@extra");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "deleteMessages") {
        core::Json td = core::Json::object();
        td["@type"] = "deleteMessages";
        td["chat_id"] = getInt64Field(req, "chat_id");
        if (req.contains("message_ids")) td["message_ids"] = req.get("message_ids");
        else td["message_ids"] = req.get("msg_ids");
        td["revoke"] = req.getBool("revoke", false);
        if (req.contains("@extra")) td["@extra"] = req.get("@extra");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "forwardMessages") {
        core::Json td = core::Json::object();
        td["@type"] = "forwardMessages";
        td["chat_id"] = getInt64Field(req, "chat_id");
        td["from_chat_id"] = getInt64Field(req, "from_chat_id");
        if (req.contains("message_ids")) {
            td["message_ids"] = req.get("message_ids");
        } else {
            core::Json ids = core::Json::array();
            ids.pushBack(getInt64Field(req, "msg_id"));
            td["message_ids"] = std::move(ids);
        }
        td["send_copy"] = false;
        td["remove_caption"] = false;
        if (req.contains("@extra")) td["@extra"] = req.get("@extra");
        out.push_back(std::move(td));
        return out;
    }

    if (type == "viewMessages") {
        core::Json td = core::Json::object();
        td["@type"] = "viewMessages";
        td["chat_id"] = getInt64Field(req, "chat_id");
        if (req.contains("message_ids")) {
            td["message_ids"] = req.get("message_ids");
        } else {
            core::Json ids = core::Json::array();
            ids.pushBack(getInt64Field(req, "msg_id"));
            td["message_ids"] = std::move(ids);
        }
        td["force_read"] = req.getBool("force_read", true);
        out.push_back(std::move(td));
        return out;
    }

    if (type == "toggleChatIsPinned") {
        core::Json td = core::Json::object();
        td["@type"] = "toggleChatIsPinned";
        core::Json cl = core::Json::object();
        cl["@type"] = "chatListMain";
        td["chat_list"] = std::move(cl);
        td["chat_id"] = getInt64Field(req, "chat_id");
        td["is_pinned"] = req.getBool("is_pinned", true);
        out.push_back(std::move(td));
        return out;
    }

    if (type == "setChatNotificationSettings" && !req.contains("notification_settings")) {
        core::Json td = core::Json::object();
        td["@type"] = "setChatNotificationSettings";
        td["chat_id"] = getInt64Field(req, "chat_id");
        core::Json ns = core::Json::object();
        ns["@type"] = "chatNotificationSettings";
        ns["use_default_mute_for"] = false;
        ns["mute_for"] = req.getBool("muted", true) ? 2147483647 : 0;
        ns["use_default_sound"] = true;
        ns["use_default_show_preview"] = true;
        ns["use_default_mute_stories"] = true;
        ns["use_default_story_sound"] = true;
        ns["use_default_show_story_poster"] = true;
        ns["use_default_disable_pinned_message_notifications"] = true;
        ns["use_default_disable_mention_notifications"] = true;
        td["notification_settings"] = std::move(ns);
        out.push_back(std::move(td));
        return out;
    }

    if (type == "loadChats" && !req.contains("chat_list")) {
        core::Json td = core::Json::object();
        td["@type"] = "loadChats";
        core::Json cl = core::Json::object();
        std::int64_t fid = getInt64Field(req, "folder_id", 0);
        if (fid > 0) {
            cl["@type"] = "chatListFolder";
            cl["chat_folder_id"] = fid;
        } else {
            cl["@type"] = "chatListMain";
        }
        td["chat_list"] = std::move(cl);
        td["limit"] = static_cast<int>(getInt64Field(req, "limit", 50));
        out.push_back(std::move(td));
        return out;
    }

    if (type == "getChatHistory") {
        std::int64_t cid = getInt64Field(req, "chat_id");
        core::Json td = core::Json::object();
        td["@type"] = "getChatHistory";
        td["chat_id"] = cid;
        td["from_message_id"] = getInt64Field(req, "from_message_id", 0);
        td["offset"] = static_cast<int>(getInt64Field(req, "offset", 0));
        td["limit"] = static_cast<int>(getInt64Field(req, "limit", 50));
        td["only_local"] = req.getBool("only_local", false);
        td["@extra"] = "hist:" + std::to_string(cid);
        out.push_back(std::move(td));
        return out;
    }

    if (type == "searchPublicChats") {
        core::Json td = core::Json::object();
        td["@type"] = "searchPublicChats";
        td["query"] = req.getString("query");
        td["@extra"] = "search_public";
        out.push_back(std::move(td));
        return out;
    }

    if (type == "downloadFile") {
        core::Json td = core::Json::object();
        td["@type"] = "downloadFile";
        td["file_id"] = static_cast<int>(getInt64Field(req, "file_id"));
        td["priority"] = static_cast<int>(getInt64Field(req, "priority", 16));
        td["offset"] = static_cast<std::int64_t>(0);
        td["limit"] = static_cast<std::int64_t>(0);
        td["synchronous"] = false;
        out.push_back(std::move(td));
        return out;
    }

    if (type == "addProxy" && !req.contains("proxy")) {
        core::Json td = core::Json::object();
        td["@type"] = "addProxy";
        core::Json p = core::Json::object();
        p["@type"] = "proxy";
        p["server"] = req.getString("server");
        p["port"] = static_cast<int>(getInt64Field(req, "port", 1080));
        core::Json pt = core::Json::object();
        std::string ptype = req.getString("proxy_type", "socks5");
        if (ptype == "mtproto") {
            pt["@type"] = "proxyTypeMtproto";
            pt["secret"] = req.getString("secret_or_password");
        } else {
            pt["@type"] = "proxyTypeSocks5";
            pt["username"] = req.getString("username");
            pt["password"] = req.getString("secret_or_password");
        }
        p["type"] = std::move(pt);
        td["proxy"] = std::move(p);
        td["enable"] = req.getBool("is_enabled", true);
        out.push_back(std::move(td));
        return out;
    }

    out.push_back(req);
    return out;
}

std::string TdlibTranslator::resolveSenderName(const core::Json& sender_id_obj) const {
    std::string st = sender_id_obj.getString("@type");
    if (st == "messageSenderUser") {
        std::int64_t uid = getInt64Field(sender_id_obj, "user_id");
        auto it = users_.find(uid);
        if (it != users_.end() && !it->second.full_name.empty()) {
            return it->second.full_name;
        }
        if (uid > 0) return "Usuario " + std::to_string(uid);
    } else if (st == "messageSenderChat") {
        std::int64_t cid = getInt64Field(sender_id_obj, "chat_id");
        auto it = chats_.find(cid);
        if (it != chats_.end() && !it->second.title.empty()) {
            return it->second.title;
        }
    }
    return {};
}

std::int64_t TdlibTranslator::resolveSenderNumericId(const core::Json& sender_id_obj) const {
    std::string st = sender_id_obj.getString("@type");
    if (st == "messageSenderUser") return getInt64Field(sender_id_obj, "user_id");
    if (st == "messageSenderChat") return getInt64Field(sender_id_obj, "chat_id");
    return 0;
}

void TdlibTranslator::registerFileTarget(std::int64_t file_id, const FileTargetRef& ref,
                                         int auto_download_priority,
                                         std::vector<core::Json>& follow_up_requests) {
    if (file_id <= 0) return;
    auto& list = file_targets_[file_id];
    bool dup = false;
    for (const auto& item : list) {
        if (item.chat_id == ref.chat_id && item.msg_id == ref.msg_id && item.kind == ref.kind) {
            dup = true;
            break;
        }
    }
    if (!dup) list.push_back(ref);

    if (auto_download_priority > 0 && requested_downloads_.find(file_id) == requested_downloads_.end()) {
        requested_downloads_.insert(file_id);
        core::Json dl = core::Json::object();
        dl["@type"] = "downloadFile";
        dl["file_id"] = file_id;
        dl["priority"] = auto_download_priority;
        dl["offset"] = static_cast<std::int64_t>(0);
        dl["limit"] = static_cast<std::int64_t>(0);
        dl["synchronous"] = false;
        follow_up_requests.push_back(std::move(dl));
    }
}

void TdlibTranslator::extractMessageContent(const core::Json& content,
                                            std::int64_t chat_id,
                                            std::int64_t msg_id,
                                            core::Json& out,
                                            std::vector<core::Json>& follow_up_requests) {
    std::string ctype = content.getString("@type");
    std::string text_plain;
    std::string ent_json = "[]";

    if (ctype == "messageText") {
        out["content_type"] = "text";
        parseTdFormattedText(content.get("text"), text_plain, ent_json);
        if (content.contains("link_preview") && content.get("link_preview").isObject()) {
            const auto& lp = content.get("link_preview");
            out["web_preview_url"] = lp.getString("url");
            out["web_preview_title"] = lp.getString("title");
            out["web_preview_desc"] = lp.get("description").getString("text");
        }
    } else if (ctype == "messagePhoto") {
        out["content_type"] = "photo";
        parseTdFormattedText(content.get("caption"), text_plain, ent_json);
        const auto& sizes = content.get("photo").get("sizes").asArray();
        const core::Json* thumb_sz = nullptr;
        const core::Json* main_sz = nullptr;
        std::int64_t best_thumb_area = -1;
        std::int64_t best_main_area = -1;

        for (const auto& sz : sizes) {
            std::int64_t area = getInt64Field(sz, "width") * getInt64Field(sz, "height");
            std::string stype = sz.getString("type");
            if (!thumb_sz || stype == "m" || (stype == "s" && best_thumb_area < 0) ||
                (best_thumb_area > 0 && area > 0 && area < best_thumb_area && stype != "i")) {
                if (best_thumb_area < 0 || stype == "m" || area < best_thumb_area) {
                    thumb_sz = &sz;
                    best_thumb_area = area;
                }
            }
            if (!main_sz || area >= best_main_area) {
                main_sz = &sz;
                best_main_area = area;
            }
        }

        if (main_sz) {
            const auto& f = main_sz->get("photo");
            std::int64_t fid = getInt64Field(f, "id");
            out["media_file_id"] = fid;
            out["media_width"] = getInt64Field(*main_sz, "width");
            out["media_height"] = getInt64Field(*main_sz, "height");
            out["media_size_bytes"] = getInt64Field(f, "expected_size", getInt64Field(f, "size"));
            out["media_mime"] = "image/jpeg";
            const auto& loc = f.get("local");
            if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
                out["media_local_path"] = loc.getString("path");
            }
        }
        if (thumb_sz) {
            const auto& tf = thumb_sz->get("photo");
            std::int64_t tfid = getInt64Field(tf, "id");
            std::int64_t exp_sz = getInt64Field(tf, "expected_size", getInt64Field(tf, "size"));
            const auto& loc = tf.get("local");
            if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
                out["media_thumb_path"] = loc.getString("path");
            } else if (tfid > 0 && (exp_sz == 0 || exp_sz <= 65536)) {
                registerFileTarget(tfid, FileTargetRef{chat_id, msg_id, "thumb"}, 8, follow_up_requests);
            }
        }
    } else if (ctype == "messageVoiceNote") {
        out["content_type"] = "voice";
        parseTdFormattedText(content.get("caption"), text_plain, ent_json);
        const auto& vn = content.get("voice_note");
        const auto& vf = vn.get("voice");
        out["media_file_id"] = getInt64Field(vf, "id");
        out["media_duration_sec"] = getInt64Field(vn, "duration");
        out["media_mime"] = vn.getString("mime_type", "audio/ogg");
        out["media_size_bytes"] = getInt64Field(vf, "expected_size", getInt64Field(vf, "size"));
        out["voice_waveform_json"] = decodeWaveformFromBase64(vn.getString("waveform"));
        const auto& loc = vf.get("local");
        if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
            out["media_local_path"] = loc.getString("path");
        }
    } else if (ctype == "messageVideo") {
        out["content_type"] = "video";
        parseTdFormattedText(content.get("caption"), text_plain, ent_json);
        const auto& vid = content.get("video");
        const auto& vf = vid.get("video");
        out["media_file_id"] = getInt64Field(vf, "id");
        out["media_file_name"] = vid.getString("file_name", "video.mp4");
        out["media_mime"] = vid.getString("mime_type", "video/mp4");
        out["media_duration_sec"] = getInt64Field(vid, "duration");
        out["media_width"] = getInt64Field(vid, "width");
        out["media_height"] = getInt64Field(vid, "height");
        out["media_size_bytes"] = getInt64Field(vf, "expected_size", getInt64Field(vf, "size"));
        const auto& loc = vf.get("local");
        if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
            out["media_local_path"] = loc.getString("path");
        }
        if (vid.contains("thumbnail")) {
            const auto& tf = vid.get("thumbnail").get("file");
            std::int64_t tfid = getInt64Field(tf, "id");
            const auto& tloc = tf.get("local");
            if (tloc.getBool("is_downloading_completed") && !tloc.getString("path").empty()) {
                out["media_thumb_path"] = tloc.getString("path");
            } else if (tfid > 0) {
                registerFileTarget(tfid, FileTargetRef{chat_id, msg_id, "thumb"}, 4, follow_up_requests);
            }
        }
    } else if (ctype == "messageDocument" || ctype == "messageAnimation" || ctype == "messageAudio") {
        out["content_type"] = "document";
        parseTdFormattedText(content.get("caption"), text_plain, ent_json);
        std::string obj_key = (ctype == "messageAnimation") ? "animation"
                              : (ctype == "messageAudio" ? "audio" : "document");
        const auto& doc = content.get(obj_key);
        const auto& df = doc.get(obj_key);
        out["media_file_id"] = getInt64Field(df, "id");
        std::string fname = doc.getString("file_name");
        if (fname.empty() && ctype == "messageAudio") {
            fname = doc.getString("title", "audio") + ".mp3";
        }
        out["media_file_name"] = fname.empty() ? "arquivo" : fname;
        out["media_mime"] = doc.getString("mime_type");
        out["media_size_bytes"] = getInt64Field(df, "expected_size", getInt64Field(df, "size"));
        const auto& loc = df.get("local");
        if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
            out["media_local_path"] = loc.getString("path");
        }
    } else if (ctype == "messageSticker") {
        const auto& st = content.get("sticker");
        std::string fmt = st.get("format").getString("@type");
        std::string emoji = st.getString("emoji");
        if (fmt == "stickerFormatWebp" || fmt.empty()) {
            out["content_type"] = "sticker";
            const auto& sf = st.get("sticker");
            std::int64_t fid = getInt64Field(sf, "id");
            std::int64_t fsz = getInt64Field(sf, "expected_size", getInt64Field(sf, "size"));
            out["media_file_id"] = fid;
            out["media_width"] = getInt64Field(st, "width");
            out["media_height"] = getInt64Field(st, "height");
            out["media_size_bytes"] = fsz;
            out["media_mime"] = "image/webp";
            text_plain = emoji;
            const auto& loc = sf.get("local");
            if (loc.getBool("is_downloading_completed") && !loc.getString("path").empty()) {
                out["media_local_path"] = loc.getString("path");
            } else if (fid > 0 && (fsz == 0 || fsz <= 262144)) {
                registerFileTarget(fid, FileTargetRef{chat_id, msg_id, "sticker"}, 4, follow_up_requests);
            }
        } else {
            out["content_type"] = "unsupported";
            text_plain = core::EntityFormatter::unsupportedFallbackText() +
                         (emoji.empty() ? "" : (" (" + emoji + ")"));
        }
    } else if (ctype == "messageChatAddMembers" || ctype == "messageChatJoinByLink" ||
               ctype == "messageChatDeleteMember" || ctype == "messagePinMessage" ||
               ctype == "messageChatChangeTitle" || ctype == "messageChatUpgradeTo") {
        out["content_type"] = "service";
        if (ctype == "messageChatChangeTitle") {
            text_plain = "Titulo alterado para: " + content.getString("title");
        } else if (ctype == "messagePinMessage") {
            text_plain = "Fixou uma mensagem";
        } else if (ctype == "messageChatAddMembers" || ctype == "messageChatJoinByLink") {
            text_plain = "Entrou no grupo";
        } else if (ctype == "messageChatDeleteMember") {
            text_plain = "Saiu do grupo";
        } else {
            text_plain = "Evento do chat";
        }
    } else {
        out["content_type"] = "unsupported";
        text_plain = core::EntityFormatter::unsupportedFallbackText();
    }

    out["text_plain"] = text_plain;
    out["entities_json"] = ent_json;
}

core::Json TdlibTranslator::convertTdMessage(const core::Json& td_msg,
                                             std::vector<core::Json>& follow_up_requests) {
    core::Json m = core::Json::object();
    std::int64_t chat_id = getInt64Field(td_msg, "chat_id");
    std::int64_t msg_id = getInt64Field(td_msg, "id");
    m["chat_id"] = chat_id;
    m["msg_id"] = msg_id;

    const auto& sender_obj = td_msg.get("sender_id");
    m["sender_id"] = resolveSenderNumericId(sender_obj);
    m["sender_name"] = resolveSenderName(sender_obj);

    bool is_out = td_msg.getBool("is_outgoing", false);
    m["is_outgoing"] = is_out;

    std::string send_state = "sent";
    if (td_msg.contains("sending_state") && td_msg.get("sending_state").isObject()) {
        std::string ss = td_msg.get("sending_state").getString("@type");
        if (ss == "messageSendingStatePending") send_state = "sending";
        else if (ss == "messageSendingStateFailed") send_state = "failed";
    }
    m["send_state"] = send_state;

    if (td_msg.contains("reply_to") && td_msg.get("reply_to").isObject()) {
        const auto& rt = td_msg.get("reply_to");
        if (rt.getString("@type") == "inputMessageReplyToMessage" ||
            rt.getString("@type") == "messageReplyToMessage") {
            m["reply_to_msg_id"] = getInt64Field(rt, "message_id");
        }
    }

    if (td_msg.contains("forward_info") && td_msg.get("forward_info").isObject()) {
        const auto& fi = td_msg.get("forward_info");
        const auto& orig = fi.get("origin");
        std::string ot = orig.getString("@type");
        if (ot == "messageOriginUser") {
            std::int64_t uid = getInt64Field(orig, "sender_user_id");
            auto it = users_.find(uid);
            m["forward_from_name"] = (it != users_.end() && !it->second.full_name.empty())
                                         ? it->second.full_name : "Encaminhada";
        } else if (ot == "messageOriginChat" || ot == "messageOriginChannel") {
            std::int64_t fcid = (ot == "messageOriginChat")
                ? getInt64Field(orig, "sender_chat_id", getInt64Field(orig, "chat_id"))
                : getInt64Field(orig, "chat_id");
            auto it = chats_.find(fcid);
            std::string sig = orig.getString("author_signature");
            m["forward_from_name"] = (it != chats_.end() && !it->second.title.empty())
                                         ? it->second.title : (sig.empty() ? "Canal" : sig);
        } else if (ot == "messageOriginHiddenUser") {
            m["forward_from_name"] = orig.getString("sender_name", "Encaminhada");
        }
    }

    std::int64_t edit_date = getInt64Field(td_msg, "edit_date", 0);
    m["is_edited"] = (edit_date > 0);
    m["edited_at"] = edit_date;
    m["created_at"] = getInt64Field(td_msg, "date", static_cast<std::int64_t>(std::time(nullptr)));

    extractMessageContent(td_msg.get("content"), chat_id, msg_id, m, follow_up_requests);
    return m;
}

core::Json TdlibTranslator::convertTdChat(const core::Json& td_chat,
                                          std::vector<core::Json>& follow_up_requests) {
    core::Json c = core::Json::object();
    std::int64_t cid = getInt64Field(td_chat, "id");
    c["chat_id"] = cid;

    std::string chat_type = "private";
    std::string username;
    const auto& t = td_chat.get("type");
    std::string tt = t.getString("@type");
    if (tt == "chatTypePrivate") {
        chat_type = "private";
        auto it = users_.find(getInt64Field(t, "user_id"));
        if (it != users_.end()) username = it->second.username;
    } else if (tt == "chatTypeBasicGroup") {
        chat_type = "basic_group";
    } else if (tt == "chatTypeSupergroup") {
        chat_type = t.getBool("is_channel", false) ? "channel" : "supergroup";
        auto it = supergroup_usernames_.find(getInt64Field(t, "supergroup_id"));
        if (it != supergroup_usernames_.end()) username = it->second;
    } else if (tt == "chatTypeSecret") {
        chat_type = "secret";
    }

    std::string title = td_chat.getString("title", "Conversa");
    c["chat_type"] = chat_type;
    c["title"] = title;
    c["username"] = username;

    ChatSummary& sum = chats_[cid];
    sum.chat_id = cid;
    sum.chat_type = chat_type;
    sum.title = title;
    if (!username.empty()) sum.username = username;

    bool is_pinned = false;
    std::int64_t sort_order = 0;
    core::Json folder_ids = core::Json::array();

    for (const auto& pos : td_chat.get("positions").asArray()) {
        const auto& cl = pos.get("list");
        std::string clt = cl.getString("@type");
        if (clt == "chatListMain") {
            is_pinned = pos.getBool("is_pinned", false);
            sort_order = parseInt64(pos.get("order"), 0);
        } else if (clt == "chatListFolder" && parseInt64(pos.get("order"), 0) > 0) {
            folder_ids.pushBack(getInt64Field(cl, "chat_folder_id"));
        }
    }
    for (const auto& cl : td_chat.get("chat_lists").asArray()) {
        if (cl.getString("@type") == "chatListFolder") {
            folder_ids.pushBack(getInt64Field(cl, "chat_folder_id"));
        }
    }

    c["is_pinned"] = is_pinned;
    c["sort_order"] = sort_order;
    c["folder_ids"] = std::move(folder_ids);
    c["is_muted"] = td_chat.get("notification_settings").getInt("mute_for", 0) > 0;
    c["unread_count"] = static_cast<int>(getInt64Field(td_chat, "unread_count", 0));
    c["read_inbox_max_id"] = getInt64Field(td_chat, "last_read_inbox_message_id", 0);
    c["read_outbox_max_id"] = getInt64Field(td_chat, "last_read_outbox_message_id", 0);

    if (td_chat.contains("last_message") && td_chat.get("last_message").isObject()) {
        core::Json lm = convertTdMessage(td_chat.get("last_message"), follow_up_requests);
        c["last_msg_id"] = lm.getInt("msg_id");
        c["last_msg_preview"] = buildPreviewText(lm);
        c["last_msg_sender"] = lm.getString("sender_name");
        c["last_msg_date"] = lm.getInt("created_at");
        c["last_msg_is_out"] = lm.getBool("is_outgoing");
        c["last_msg_send_state"] = lm.getString("send_state", "sent");
    }
    return c;
}

std::vector<core::Json> TdlibTranslator::translateIncoming(const core::Json& td_upd,
                                                           std::vector<core::Json>& follow_up_requests) {
    std::vector<core::Json> events;
    std::string type = td_upd.getString("@type");

    if (type == "updateAuthorizationState") {
        const auto& ast = td_upd.get("authorization_state");
        std::string st_type = ast.getString("@type");
        if (st_type.empty()) {
            // Formato ja normalizado
            events.push_back(td_upd);
            return events;
        }
        if (st_type == "authorizationStateWaitTdlibParameters") {
            waiting_tdlib_params_ = true;
            if (hasValidApiCredentials()) {
                follow_up_requests.push_back(buildSetTdlibParameters());
            } else {
                core::Json ev = core::Json::object();
                ev["@type"] = "updateAuthorizationState";
                ev["state"] = "wait_api_credentials";
                events.push_back(std::move(ev));
            }
            return events;
        }

        core::Json ev = core::Json::object();
        ev["@type"] = "updateAuthorizationState";
        if (st_type == "authorizationStateWaitPhoneNumber") {
            waiting_tdlib_params_ = false;
            ev["state"] = "wait_phone";
        } else if (st_type == "authorizationStateWaitCode") {
            waiting_tdlib_params_ = false;
            ev["state"] = "wait_code";
        } else if (st_type == "authorizationStateWaitPassword") {
            waiting_tdlib_params_ = false;
            ev["state"] = "wait_password";
            ev["hint"] = ast.getString("password_hint");
        } else if (st_type == "authorizationStateReady") {
            waiting_tdlib_params_ = false;
            ev["state"] = "ready";
            core::Json lc = core::Json::object();
            lc["@type"] = "loadChats";
            core::Json cl = core::Json::object();
            cl["@type"] = "chatListMain";
            lc["chat_list"] = std::move(cl);
            lc["limit"] = 50;
            follow_up_requests.push_back(std::move(lc));
        } else if (st_type == "authorizationStateClosing" ||
                   st_type == "authorizationStateClosed" ||
                   st_type == "authorizationStateLoggingOut") {
            ev["state"] = "closed";
        } else {
            return events;
        }
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateUser") {
        const auto& u = td_upd.get("user");
        std::int64_t uid = getInt64Field(u, "id");
        std::string first = u.getString("first_name");
        std::string last = u.getString("last_name");
        std::string full = first;
        if (!last.empty()) {
            if (!full.empty()) full += " ";
            full += last;
        }
        std::string uname = extractUsernameObj(u);

        UserSummary& us = users_[uid];
        us.user_id = uid;
        us.full_name = full;
        us.username = uname;

        core::Json ev = core::Json::object();
        ev["@type"] = "updateUser";
        ev["user_id"] = uid;
        ev["first_name"] = first;
        ev["last_name"] = last;
        ev["username"] = uname;
        ev["phone"] = u.getString("phone_number");
        ev["is_contact"] = u.getBool("is_contact", false);
        ev["is_bot"] = (u.get("type").getString("@type") == "userTypeBot");
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateSupergroup") {
        const auto& sg = td_upd.get("supergroup");
        std::int64_t sgid = getInt64Field(sg, "id");
        std::string uname = extractUsernameObj(sg);
        if (sgid > 0 && !uname.empty()) {
            supergroup_usernames_[sgid] = uname;
        }
        return events;
    }

    if (type == "updateNewChat" || type == "chat") {
        const auto& chat_obj = (type == "updateNewChat") ? td_upd.get("chat") : td_upd;
        if (!chat_obj.isObject()) return events;
        core::Json ch = convertTdChat(chat_obj, follow_up_requests);
        ch["@type"] = "updateNewChat";
        events.push_back(std::move(ch));
        return events;
    }

    if (type == "updateChatLastMessage") {
        std::int64_t cid = getInt64Field(td_upd, "chat_id");
        core::Json patch = core::Json::object();
        patch["@type"] = "updateChatPatch";
        patch["chat_id"] = cid;

        for (const auto& pos : td_upd.get("positions").asArray()) {
            const auto& cl = pos.get("list");
            if (cl.getString("@type") == "chatListMain") {
                patch["is_pinned"] = pos.getBool("is_pinned", false);
                patch["sort_order"] = parseInt64(pos.get("order"), 0);
            }
        }
        if (td_upd.contains("last_message") && td_upd.get("last_message").isObject()) {
            core::Json lm = convertTdMessage(td_upd.get("last_message"), follow_up_requests);
            patch["last_msg_id"] = lm.getInt("msg_id");
            patch["last_msg_preview"] = buildPreviewText(lm);
            patch["last_msg_sender"] = lm.getString("sender_name");
            patch["last_msg_date"] = lm.getInt("created_at");
            patch["last_msg_is_out"] = lm.getBool("is_outgoing");
            patch["last_msg_send_state"] = lm.getString("send_state", "sent");
            lm["@type"] = "updateNewMessage";
            lm["suppress_unread_increment"] = true;
            events.push_back(std::move(lm));
        }
        events.push_back(std::move(patch));
        return events;
    }

    if (type == "updateChatPosition") {
        std::int64_t cid = getInt64Field(td_upd, "chat_id");
        const auto& pos = td_upd.get("position");
        const auto& cl = pos.get("list");
        std::string clt = cl.getString("@type");
        if (clt == "chatListMain") {
            core::Json patch = core::Json::object();
            patch["@type"] = "updateChatPatch";
            patch["chat_id"] = cid;
            patch["is_pinned"] = pos.getBool("is_pinned", false);
            patch["sort_order"] = parseInt64(pos.get("order"), 0);
            events.push_back(std::move(patch));
        } else if (clt == "chatListFolder" && parseInt64(pos.get("order"), 0) > 0) {
            core::Json fm = core::Json::object();
            fm["@type"] = "updateChatFolderMembership";
            fm["chat_id"] = cid;
            fm["folder_id"] = getInt64Field(cl, "chat_folder_id");
            events.push_back(std::move(fm));
        }
        return events;
    }

    if (type == "updateChatTitle") {
        core::Json patch = core::Json::object();
        patch["@type"] = "updateChatPatch";
        patch["chat_id"] = getInt64Field(td_upd, "chat_id");
        patch["title"] = td_upd.getString("title");
        chats_[getInt64Field(td_upd, "chat_id")].title = td_upd.getString("title");
        events.push_back(std::move(patch));
        return events;
    }

    if (type == "updateChatNotificationSettings") {
        core::Json patch = core::Json::object();
        patch["@type"] = "updateChatPatch";
        patch["chat_id"] = getInt64Field(td_upd, "chat_id");
        patch["is_muted"] = td_upd.get("notification_settings").getInt("mute_for", 0) > 0;
        events.push_back(std::move(patch));
        return events;
    }

    if (type == "updateChatReadInbox") {
        core::Json ev = core::Json::object();
        ev["@type"] = "updateChatReadInbox";
        ev["chat_id"] = getInt64Field(td_upd, "chat_id");
        ev["last_read_inbox_message_id"] = getInt64Field(td_upd, "last_read_inbox_message_id");
        ev["unread_count"] = static_cast<int>(getInt64Field(td_upd, "unread_count", 0));
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateChatReadOutbox") {
        core::Json ev = core::Json::object();
        ev["@type"] = "updateChatReadOutbox";
        ev["chat_id"] = getInt64Field(td_upd, "chat_id");
        ev["last_read_outbox_message_id"] = getInt64Field(td_upd, "last_read_outbox_message_id");
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateChatFolders") {
        if (td_upd.contains("chat_folders")) {
            int idx = 0;
            core::Json list = core::Json::array();
            for (const auto& cf : td_upd.get("chat_folders").asArray()) {
                core::Json item = core::Json::object();
                item["folder_id"] = getInt64Field(cf, "id");
                std::string title = cf.get("name").get("text").getString("text");
                if (title.empty()) title = cf.getString("title", "Pasta");
                item["title"] = title;
                item["sort_index"] = idx++;
                list.pushBack(std::move(item));
            }
            core::Json ev = core::Json::object();
            ev["@type"] = "updateChatFoldersList";
            ev["folders"] = std::move(list);
            events.push_back(std::move(ev));
        } else {
            events.push_back(td_upd);
        }
        return events;
    }

    if (type == "updateNewMessage") {
        const auto& msg = td_upd.get("message");
        if (!msg.isObject()) return events;
        const auto& ss = msg.get("sending_state");
        if (msg.getBool("is_outgoing", false) && ss.isObject() &&
            ss.getString("@type") == "messageSendingStatePending") {
            // EngineApp ja inseriu e exibiu a mensagem otimista local (client_uuid);
            // updateMessageSendSucceeded / Failed ira reconciliar para o msg_id final.
            return events;
        }
        core::Json ev = convertTdMessage(msg, follow_up_requests);
        ev["@type"] = "updateNewMessage";
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "message") {
        std::string extra = td_upd.getString("@extra");
        std::int64_t cid = getInt64Field(td_upd, "chat_id");
        std::int64_t mid = getInt64Field(td_upd, "id");
        const auto& ss = td_upd.get("sending_state");
        if (!extra.empty() && ss.isObject() && ss.getString("@type") == "messageSendingStatePending") {
            pending_msg_uuids_[{cid, mid}] = extra;
            return events;
        }
        // Pode ser retorno de editMessageText ou sendMessage sincrono
        core::Json conv = convertTdMessage(td_upd, follow_up_requests);
        if (conv.getBool("is_edited", false)) {
            conv["@type"] = "updateMessageContent";
            events.push_back(std::move(conv));
        }
        return events;
    }

    if (type == "updateMessageSendSucceeded") {
        const auto& msg = td_upd.get("message");
        std::int64_t cid = getInt64Field(msg, "chat_id");
        std::int64_t new_mid = getInt64Field(msg, "id");
        std::int64_t old_mid = getInt64Field(td_upd, "old_message_id");

        std::string uuid = td_upd.getString("client_uuid");
        auto it = pending_msg_uuids_.find({cid, old_mid});
        if (it != pending_msg_uuids_.end()) {
            uuid = it->second;
            pending_msg_uuids_.erase(it);
        }
        core::Json ev = core::Json::object();
        ev["@type"] = "updateMessageSendSucceeded";
        ev["chat_id"] = cid;
        ev["client_uuid"] = uuid;
        ev["msg_id"] = new_mid;
        ev["old_msg_id"] = old_mid;
        ev["send_state"] = "sent";
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateMessageSendFailed") {
        const auto& msg = td_upd.get("message");
        std::int64_t cid = getInt64Field(msg, "chat_id");
        std::int64_t old_mid = getInt64Field(td_upd, "old_message_id");
        std::string uuid;
        auto it = pending_msg_uuids_.find({cid, old_mid});
        if (it != pending_msg_uuids_.end()) {
            uuid = it->second;
            pending_msg_uuids_.erase(it);
        }
        const auto& err = td_upd.get("error");
        int code = static_cast<int>(getInt64Field(err, "code", 400));
        std::string emsg = err.getString("message", "SEND_FAILED");
        int retry_sec = extractFloodWaitSeconds(emsg);

        core::Json ev = core::Json::object();
        ev["@type"] = "error";
        ev["code"] = (retry_sec > 0) ? 420 : code;
        ev["message"] = emsg;
        if (retry_sec > 0) ev["retry_after_sec"] = retry_sec;
        if (!uuid.empty()) ev["@extra"] = uuid;
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateMessageContent") {
        std::int64_t cid = getInt64Field(td_upd, "chat_id");
        std::int64_t mid = getInt64Field(td_upd, "message_id");
        core::Json ev = core::Json::object();
        ev["@type"] = "updateMessageContent";
        ev["chat_id"] = cid;
        ev["msg_id"] = mid;
        ev["edited_at"] = static_cast<std::int64_t>(std::time(nullptr));
        extractMessageContent(td_upd.get("new_content"), cid, mid, ev, follow_up_requests);
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateDeleteMessages") {
        if (td_upd.getBool("from_cache", false)) return events;
        core::Json ev = core::Json::object();
        ev["@type"] = "updateDeleteMessages";
        ev["chat_id"] = getInt64Field(td_upd, "chat_id");
        ev["msg_ids"] = td_upd.get("message_ids");
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "messages") {
        std::string extra = td_upd.getString("@extra");
        std::int64_t cid = 0;
        if (extra.compare(0, 5, "hist:") == 0) {
            cid = std::strtoll(extra.c_str() + 5, nullptr, 10);
        }
        core::Json arr = core::Json::array();
        for (const auto& msg : td_upd.get("messages").asArray()) {
            core::Json conv = convertTdMessage(msg, follow_up_requests);
            if (cid == 0) cid = conv.getInt("chat_id");
            arr.pushBack(std::move(conv));
        }
        core::Json ev = core::Json::object();
        ev["@type"] = "updateHistoryMessages";
        ev["chat_id"] = cid;
        ev["messages"] = std::move(arr);
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "updateFile" || type == "file") {
        const auto& f = (type == "updateFile") ? td_upd.get("file") : td_upd;
        const auto& loc = f.get("local");
        if (loc.getBool("is_downloading_completed", false) && !loc.getString("path").empty()) {
            std::int64_t fid = getInt64Field(f, "id");
            core::Json ev = core::Json::object();
            ev["@type"] = "updateFileReady";
            ev["file_id"] = fid;
            ev["local_path"] = loc.getString("path");
            ev["size_bytes"] = getInt64Field(f, "expected_size", getInt64Field(f, "size"));
            core::Json targets = core::Json::array();
            auto it = file_targets_.find(fid);
            if (it != file_targets_.end()) {
                for (const auto& r : it->second) {
                    core::Json jt = core::Json::object();
                    jt["chat_id"] = r.chat_id;
                    jt["msg_id"] = r.msg_id;
                    jt["kind"] = r.kind;
                    targets.pushBack(std::move(jt));
                }
            }
            ev["targets"] = std::move(targets);
            events.push_back(std::move(ev));
        }
        return events;
    }

    if (type == "chats") {
        core::Json ev = core::Json::object();
        ev["@type"] = "chats";
        if (td_upd.contains("@extra")) ev["@extra"] = td_upd.get("@extra");
        core::Json items = core::Json::array();
        for (const auto& id_val : td_upd.get("chat_ids").asArray()) {
            std::int64_t cid = parseInt64(id_val);
            if (cid == 0) continue;
            core::Json item = core::Json::object();
            item["chat_id"] = cid;
            auto it = chats_.find(cid);
            if (it != chats_.end()) {
                item["chat_type"] = it->second.chat_type;
                item["title"] = it->second.title;
                item["username"] = it->second.username;
            } else {
                item["chat_type"] = "channel";
                item["title"] = "Chat " + std::to_string(cid);
                core::Json gc = core::Json::object();
                gc["@type"] = "getChat";
                gc["chat_id"] = cid;
                follow_up_requests.push_back(std::move(gc));
            }
            items.pushBack(std::move(item));
        }
        ev["items"] = std::move(items);
        events.push_back(std::move(ev));
        return events;
    }

    if (type == "error") {
        int code = static_cast<int>(getInt64Field(td_upd, "code", 400));
        std::string msg = td_upd.getString("message");
        int retry = static_cast<int>(getInt64Field(td_upd, "retry_after_sec", 0));
        if (retry <= 0) retry = extractFloodWaitSeconds(msg);

        core::Json ev = core::Json::object();
        ev["@type"] = "error";
        ev["code"] = (retry > 0) ? 420 : code;
        ev["message"] = msg;
        if (retry > 0) ev["retry_after_sec"] = retry;
        if (td_upd.contains("@extra")) ev["@extra"] = td_upd.get("@extra");
        events.push_back(std::move(ev));
        return events;
    }

    return events;
}

} // namespace estagigram::engine
