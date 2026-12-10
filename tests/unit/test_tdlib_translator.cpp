#include "estagigram/core/EntityFormatter.hpp"
#include "estagigram/engine/TdlibTranslator.hpp"

#include <cassert>
#include <cstdio>
#include <vector>

using namespace estagigram::core;
using namespace estagigram::engine;

int main() {
    TdlibTranslator tr;
    BackendConfig cfg;
    cfg.data_dir = "/tmp/td_test";
    cfg.files_dir = "/tmp/td_test/files";
    cfg.api_id = 0;
    cfg.api_hash = "";
    cfg.use_test_dc = false;
    tr.setConfig(cfg);

    // 1. Sem credenciais -> wait_api_credentials
    Json wait_params = Json::object();
    wait_params["@type"] = "updateAuthorizationState";
    Json ast = Json::object();
    ast["@type"] = "authorizationStateWaitTdlibParameters";
    wait_params["authorization_state"] = ast;

    std::vector<Json> follow_ups;
    auto ev1 = tr.translateIncoming(wait_params, follow_ups);
    assert(ev1.size() == 1);
    assert(ev1[0].getString("state") == "wait_api_credentials");
    assert(follow_ups.empty());

    // 2. Configurar credenciais em runtime -> dispara setTdlibParameters v1.8.71 plano
    Json set_creds = Json::object();
    set_creds["@type"] = "configureApiCredentials";
    set_creds["api_id"] = 246810;
    set_creds["api_hash"] = "0123456789abcdef0123456789abcdef";
    set_creds["use_test_dc"] = true;
    auto out_creds = tr.translateOutgoing(set_creds);
    assert(out_creds.size() == 1);
    assert(out_creds[0].getString("@type") == "setTdlibParameters");
    assert(out_creds[0].getInt("api_id") == 246810);
    assert(out_creds[0].getString("api_hash") == "0123456789abcdef0123456789abcdef");
    assert(out_creds[0].getBool("use_test_dc") == true);
    assert(out_creds[0].contains("database_encryption_key"));

    // 3. Ready -> loadChats automatico
    Json ready = Json::object();
    ready["@type"] = "updateAuthorizationState";
    Json ast_r = Json::object();
    ast_r["@type"] = "authorizationStateReady";
    ready["authorization_state"] = ast_r;
    follow_ups.clear();
    auto ev_ready = tr.translateIncoming(ready, follow_ups);
    assert(ev_ready.size() == 1);
    assert(ev_ready[0].getString("state") == "ready");
    assert(follow_ups.size() == 1);
    assert(follow_ups[0].getString("@type") == "loadChats");

    // 4. updateUser + updateNewChat com order int64 como string + channel
    Json u_upd = Json::object();
    u_upd["@type"] = "updateUser";
    Json usr = Json::object();
    usr["id"] = static_cast<std::int64_t>(501);
    usr["first_name"] = "Ana";
    usr["last_name"] = "Clara";
    Json unames = Json::object();
    unames["editable_username"] = "anaclara";
    usr["usernames"] = unames;
    u_upd["user"] = usr;
    follow_ups.clear();
    auto ev_u = tr.translateIncoming(u_upd, follow_ups);
    assert(ev_u.size() == 1);
    assert(ev_u[0].getString("username") == "anaclara");

    Json c_upd = Json::object();
    c_upd["@type"] = "updateNewChat";
    Json ch = Json::object();
    ch["id"] = static_cast<std::int64_t>(-1001234567890LL);
    Json ct = Json::object();
    ct["@type"] = "chatTypeSupergroup";
    ct["supergroup_id"] = static_cast<std::int64_t>(1234567890LL);
    ct["is_channel"] = true;
    ch["type"] = ct;
    ch["title"] = "Canal BB10";
    ch["unread_count"] = 3;

    Json pos = Json::object();
    Json cl_main = Json::object();
    cl_main["@type"] = "chatListMain";
    pos["list"] = cl_main;
    pos["is_pinned"] = true;
    pos["order"] = "72057594037927936";
    Json pos_arr = Json::array();
    pos_arr.pushBack(pos);
    ch["positions"] = pos_arr;
    c_upd["chat"] = ch;

    follow_ups.clear();
    auto ev_c = tr.translateIncoming(c_upd, follow_ups);
    assert(ev_c.size() == 1);
    assert(ev_c[0].getString("@type") == "updateNewChat");
    assert(ev_c[0].getInt("chat_id") == -1001234567890LL);
    assert(ev_c[0].getString("chat_type") == "channel");
    assert(ev_c[0].getBool("is_pinned") == true);
    assert(ev_c[0].getInt("sort_order") == 72057594037927936LL);

    // 5. Envio de texto com UTF-8 multi-byte (emoji 4 bytes = 2 UTF-16 code units)
    std::string raw_txt = "Olá 🎉 **Q5**"; // 'á' = 2 bytes / 1 UTF-16, emoji = 4 bytes / 2 UTF-16
    auto fmt = EntityFormatter::parseMarkdown(raw_txt);
    Json send_txt = Json::object();
    send_txt["@type"] = "sendMessage";
    send_txt["chat_id"] = static_cast<std::int64_t>(1001);
    send_txt["client_uuid"] = "uuid-txt-1";
    send_txt["text_plain"] = fmt.text_plain;
    send_txt["entities_json"] = EntityFormatter::serializeEntitiesJson(fmt.entities);
    send_txt["reply_to_msg_id"] = static_cast<std::int64_t>(55);
    auto td_send_txt = tr.translateOutgoing(send_txt);
    assert(td_send_txt.size() == 1);
    assert(td_send_txt[0].get("@type").asString() == "sendMessage");
    assert(td_send_txt[0].get("reply_to").getString("@type") == "inputMessageReplyToMessage");
    const auto& ic_txt = td_send_txt[0].get("input_message_content");
    assert(ic_txt.getString("@type") == "inputMessageText");
    const auto& td_ents = ic_txt.get("text").get("entities").asArray();
    assert(td_ents.size() == 1);
    // "Olá 🎉 " -> O(1) l(1) á(1) sp(1) 🎉(2) sp(1) = 7 UTF-16 units!
    assert(td_ents[0].getInt("offset") == 7);
    assert(td_ents[0].getInt("length") == 2);

    // 6. Envio de midia com wrappers TDLib v1.8.71 (inputPhoto, inputVideo, inputDocument, inputVoiceNote)
    Json send_photo = Json::object();
    send_photo["@type"] = "sendMessage";
    send_photo["chat_id"] = static_cast<std::int64_t>(1001);
    send_photo["action_type"] = "send_media";
    send_photo["media_local_path"] = "/tmp/pic.jpg";
    auto out_p = tr.translateOutgoing(send_photo);
    assert(out_p[0].get("input_message_content").getString("@type") == "inputMessagePhoto");
    assert(out_p[0].get("input_message_content").get("photo").getString("@type") == "inputPhoto");
    assert(out_p[0].get("input_message_content").get("photo").get("photo").getString("@type") == "inputFileLocal");

    Json send_voice = Json::object();
    send_voice["@type"] = "sendMessage";
    send_voice["chat_id"] = static_cast<std::int64_t>(1001);
    send_voice["action_type"] = "send_voice";
    send_voice["media_local_path"] = "/tmp/voice.ogg";
    send_voice["duration_sec"] = 4;
    send_voice["voice_waveform_json"] = "[5, 10, 20, 31]";
    auto out_v = tr.translateOutgoing(send_voice);
    const auto& ic_v = out_v[0].get("input_message_content");
    assert(ic_v.getString("@type") == "inputMessageVoiceNote");
    assert(ic_v.get("voice_note").getString("@type") == "inputVoiceNote");
    assert(ic_v.get("voice_note").get("voice_note").getString("@type") == "inputFileLocal");
    assert(!ic_v.get("voice_note").getString("waveform").empty());

    Json send_doc = Json::object();
    send_doc["@type"] = "sendMessage";
    send_doc["chat_id"] = static_cast<std::int64_t>(1001);
    send_doc["action_type"] = "send_media";
    send_doc["media_local_path"] = "/tmp/manual.pdf";
    auto out_d = tr.translateOutgoing(send_doc);
    assert(out_d[0].get("input_message_content").get("document").getString("@type") == "inputDocument");

    // 7. Correlacao message(pending) -> updateMessageSendSucceeded(old_message_id)
    Json pending = Json::object();
    pending["@type"] = "message";
    pending["@extra"] = "uuid-txt-1";
    pending["chat_id"] = static_cast<std::int64_t>(1001);
    pending["id"] = static_cast<std::int64_t>(9999001);
    Json ss = Json::object();
    ss["@type"] = "messageSendingStatePending";
    pending["sending_state"] = ss;
    follow_ups.clear();
    assert(tr.translateIncoming(pending, follow_ups).empty());

    Json succ = Json::object();
    succ["@type"] = "updateMessageSendSucceeded";
    succ["old_message_id"] = static_cast<std::int64_t>(9999001);
    Json smsg = Json::object();
    smsg["chat_id"] = static_cast<std::int64_t>(1001);
    smsg["id"] = static_cast<std::int64_t>(1048576);
    succ["message"] = smsg;
    auto ev_s = tr.translateIncoming(succ, follow_ups);
    assert(ev_s.size() == 1);
    assert(ev_s[0].getString("@type") == "updateMessageSendSucceeded");
    assert(ev_s[0].getString("client_uuid") == "uuid-txt-1");
    assert(ev_s[0].getInt("msg_id") == 1048576);

    // 8. Foto recebida: baixa thumb (<= 64 KB), NAO baixa imagem grande (RNF-03)
    auto new_photo = Json::parse(R"({
        "@type": "updateNewMessage",
        "message": {
            "@type": "message",
            "id": 777,
            "chat_id": -1001234567890,
            "sender_id": {"@type": "messageSenderChat", "chat_id": -1001234567890},
            "is_outgoing": false,
            "date": 1700000100,
            "forward_info": {
                "@type": "messageForwardInfo",
                "origin": {"@type": "messageOriginChat", "sender_chat_id": -1001234567890, "author_signature": "Admin"}
            },
            "content": {
                "@type": "messagePhoto",
                "photo": {
                    "sizes": [
                        {"type": "s", "width": 90, "height": 90, "photo": {"id": 8801, "expected_size": 3200, "local": {"is_downloading_completed": false, "path": ""}}},
                        {"type": "y", "width": 1280, "height": 1280, "photo": {"id": 8802, "expected_size": 350000, "local": {"is_downloading_completed": false, "path": ""}}}
                    ]
                },
                "caption": {"text": "Legenda", "entities": []}
            }
        }
    })");
    assert(new_photo.has_value());
    follow_ups.clear();
    auto ev_ph = tr.translateIncoming(*new_photo, follow_ups);
    assert(ev_ph.size() == 1);
    assert(ev_ph[0].getString("content_type") == "photo");
    assert(ev_ph[0].getInt("media_file_id") == 8802);
    assert(ev_ph[0].getString("forward_from_name") == "Canal BB10");
    assert(follow_ups.size() == 1);
    assert(follow_ups[0].getString("@type") == "downloadFile");
    assert(follow_ups[0].getInt("file_id") == 8801);

    // 9. FLOOD_WAIT extraction & proxy serialization
    assert(TdlibTranslator::extractFloodWaitSeconds("FLOOD_WAIT_42") == 42);
    assert(TdlibTranslator::extractFloodWaitSeconds("Too Many Requests: retry after 17") == 17);

    Json p_req = Json::object();
    p_req["@type"] = "addProxy";
    p_req["server"] = "proxy.example.com";
    p_req["port"] = 443;
    p_req["proxy_type"] = "mtproto";
    p_req["secret_or_password"] = "dd0001020304";
    p_req["is_enabled"] = true;
    auto out_prx = tr.translateOutgoing(p_req);
    assert(out_prx.size() == 1);
    assert(out_prx[0].get("proxy").get("type").getString("@type") == "proxyTypeMtproto");

    // 10. setChatNotificationSettings inclui campos de stories do TDLib v1.8.71
    Json mute_req = Json::object();
    mute_req["@type"] = "setChatNotificationSettings";
    mute_req["chat_id"] = static_cast<std::int64_t>(1001);
    mute_req["muted"] = true;
    auto out_mute = tr.translateOutgoing(mute_req);
    assert(out_mute[0].get("notification_settings").contains("use_default_mute_stories"));

    std::printf("test_tdlib_translator: OK\n");
    return 0;
}
