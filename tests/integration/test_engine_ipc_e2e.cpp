#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/IpcClientSync.hpp"
#include "estagigram/core/IpcFraming.hpp"
#include "estagigram/engine/EngineApp.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <sys/stat.h>
#include <thread>

using namespace estagigram::core;
using namespace estagigram::engine;

int main() {
    auto tmp_dir = std::filesystem::temp_directory_path() / "estagigram_test_e2e";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    EngineApp app(createMockTelegramBackend(), createMockHubBackend());
    EngineOptions opts;
    opts.data_dir = tmp_dir.string();
    opts.asset_dir = "res_hub";
    opts.enable_hub = true;

    std::string err;
    assert(app.start(opts, &err) && err.empty());
    assert(app.ipcPort() > 0);

    // 1. Conexao IPC autenticada UI + token invalido rejeitado (TC-UNIT-SEC-01)
    IpcClientSync ui;
    assert(ui.connectAndAuth("127.0.0.1", app.ipcPort(), app.ipcToken(), "ui"));

    IpcClientSync intruder;
    assert(!intruder.connectAndAuth("127.0.0.1", app.ipcPort(), "token-falso", "ui"));

    // 2. Caminho B: estado inicial wait_api_credentials, validacoes e persistencia 0600
    auto st0 = ui.call("auth.get_state");
    assert(st0 && st0->get("result").getString("state") == "wait_api_credentials");
    assert(!st0->get("result").getBool("has_api_credentials"));
    assert(!st0->get("result").getBool("api_credentials_embedded"));

    Json bad_phone = Json::object();
    bad_phone["phone"] = "+5511999990000";
    auto r_nogo = ui.call("auth.set_phone", bad_phone);
    assert(r_nogo && !r_nogo->getBool("ok")); // Deve recusar antes de ter API ID/Hash

    Json bad_creds = Json::object();
    bad_creds["api_id"] = "abc";
    bad_creds["api_hash"] = "short";
    auto r_badc = ui.call("auth.set_api_credentials", bad_creds);
    assert(r_badc && !r_badc->getBool("ok"));

    Json good_creds = Json::object();
    good_creds["api_id"] = 987654;
    good_creds["api_hash"] = "0123456789abcdef0123456789abcdef";
    good_creds["use_test_dc"] = true;
    auto r_goodc = ui.call("auth.set_api_credentials", good_creds);
    assert(r_goodc && r_goodc->getBool("ok"));
    assert(r_goodc->get("result").getBool("saved"));

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    auto st_wp = ui.call("auth.get_state");
    assert(st_wp && st_wp->get("result").getString("state") == "wait_phone");
    assert(st_wp->get("result").getBool("has_api_credentials"));
    assert(st_wp->get("result").getInt("api_id") == 987654);
    assert(!st_wp->get("result").contains("api_hash")); // Segredo nunca exposto no IPC

    struct stat sb {};
    std::string api_file = (tmp_dir / "telegram_api.json").string();
    assert(::stat(api_file.c_str(), &sb) == 0);
    assert((sb.st_mode & 0777) == 0600);

    // API_ID_INVALID simulado retorna usuario para wait_api_credentials
    Json inv_phone = Json::object();
    inv_phone["phone"] = "+000invalid";
    assert(ui.call("auth.set_phone", inv_phone)->getBool("ok"));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    auto st_retry = ui.call("auth.get_state");
    assert(st_retry && st_retry->get("result").getString("state") == "wait_api_credentials");

    // Reconfigura e conclui Login + 2FA
    good_creds["use_test_dc"] = false;
    assert(ui.call("auth.set_api_credentials", good_creds)->getBool("ok"));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    Json p_phone = Json::object();
    p_phone["phone"] = "+5511999990000"; // gatilho de 2FA no mock
    auto r1 = ui.call("auth.set_phone", p_phone);
    assert(r1 && r1->getBool("ok"));

    Json p_code = Json::object();
    p_code["code"] = "12345";
    auto r2 = ui.call("auth.check_code", p_code);
    assert(r2 && r2->getBool("ok"));

    auto st = ui.call("auth.get_state");
    assert(st && st->get("result").getString("state") == "wait_password");

    Json p_pwd = Json::object();
    p_pwd["password"] = "estagigram2fa";
    auto r3 = ui.call("auth.check_password", p_pwd);
    assert(r3 && r3->getBool("ok"));

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    auto st_ready = ui.call("auth.get_state");
    assert(st_ready && st_ready->get("result").getString("state") == "ready");

    // 3. Pastas e lista de chats
    auto folders = ui.call("folders.list");
    assert(folders && folders->get("result").get("folders").asArray().size() == 2);

    auto chats = ui.call("chats.list");
    assert(chats && chats->get("result").get("chats").asArray().size() == 3);
    assert(chats->get("result").get("chats").asArray()[0].getInt("chat_id") == 1001); // fixado no topo

    // 4. Envio em tempo real + confirmacao read_outbox (tique duplo)
    Json send_p = Json::object();
    send_p["chat_id"] = static_cast<std::int64_t>(1001);
    send_p["text"] = "Ola **Estagigram** no Q5";
    auto sresp = ui.call("messages.send", send_p);
    assert(sresp && sresp->getBool("ok"));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    Json hist_p = Json::object();
    hist_p["chat_id"] = static_cast<std::int64_t>(1001);
    auto hist = ui.call("messages.history", hist_p);
    assert(hist && hist->get("result").get("messages").asArray().size() >= 2);
    const auto& last_msg = hist->get("result").get("messages").asArray().back();
    assert(last_msg.getString("send_state") == "read");

    // 5. Edicao + busca local FTS4 + download sob demanda
    std::int64_t mid = last_msg.getInt("msg_id");
    Json edit_p = Json::object();
    edit_p["chat_id"] = static_cast<std::int64_t>(1001);
    edit_p["msg_id"] = mid;
    edit_p["text"] = "Mensagem editada pesquisaalvo";
    assert(ui.call("messages.edit", edit_p)->getBool("ok"));

    Json search_p = Json::object();
    search_p["query"] = "pesquisaalvo";
    auto sres = ui.call("search.local", search_p);
    assert(sres && sres->get("result").get("messages").asArray().size() == 1);

    Json dl_p = Json::object();
    dl_p["file_id"] = static_cast<std::int64_t>(4242);
    auto dl_res = ui.call("media.download", dl_p);
    assert(dl_res && dl_res->getBool("ok") && dl_res->get("result").getBool("requested"));

    // 6. Modo offline + fila outbox + reconexao
    Json net_off = Json::object();
    net_off["net_type"] = "offline";
    assert(ui.call("test.simulate_network", net_off)->getBool("ok"));

    Json off_send = Json::object();
    off_send["chat_id"] = static_cast<std::int64_t>(1002);
    off_send["text"] = "Mensagem redigida offline";
    assert(ui.call("messages.send", off_send)->getBool("ok"));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    auto status_off = ui.call("engine.status");
    assert(status_off && status_off->get("result").getInt("pending_outbox") >= 1);

    Json net_on = Json::object();
    net_on["net_type"] = "wifi";
    assert(ui.call("test.simulate_network", net_on)->getBool("ok"));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));

    auto status_on = ui.call("engine.status");
    assert(status_on && status_on->get("result").getInt("pending_outbox") == 0);

    // 7. BlackBerry Hub Quick Reply Card (TC-INT-IPC-02)
    IpcClientSync card;
    assert(card.connectAndAuth("127.0.0.1", app.ipcPort(), app.ipcToken(), "hub_card"));

    Json qr_p = Json::object();
    qr_p["chat_id"] = static_cast<std::int64_t>(1003);
    qr_p["text"] = "Respondido direto do Hub!";
    qr_p["mark_read"] = true;
    auto qr_resp = card.call("hub.quick_reply", qr_p);
    assert(qr_resp && qr_resp->getBool("ok"));

    Json get_p = Json::object();
    get_p["chat_id"] = static_cast<std::int64_t>(1003);
    auto ch1003 = card.call("chats.get", get_p);
    assert(ch1003 && ch1003->get("result").get("chat").getInt("unread_count") == 0);

    // 8. Acao silenciosa MARKUNREAD vinda do BPS Navigator
    InvokeActionEvent mark_unread;
    mark_unread.action = HubMapper::kActionMarkUnread;
    mark_unread.uri = "pim:application/vnd.estagiarius.estagigram.chat?chat_id=1003";
    app.handleInvokeAction(mark_unread);
    ch1003 = card.call("chats.get", get_p);
    assert(ch1003 && ch1003->get("result").get("chat").getInt("unread_count") == 1);

    card.disconnect();
    ui.disconnect();
    app.stop();

    // 9. Reinicia EngineApp e confirma persistencia automatica de telegram_api.json + clear_api_credentials
    EngineApp app2(createMockTelegramBackend(), createMockHubBackend());
    assert(app2.start(opts, &err) && err.empty());
    IpcClientSync ui2;
    assert(ui2.connectAndAuth("127.0.0.1", app2.ipcPort(), app2.ipcToken(), "ui"));
    auto st_persist = ui2.call("auth.get_state");
    assert(st_persist && st_persist->get("result").getString("state") == "wait_phone");
    assert(st_persist->get("result").getInt("api_id") == 987654);

    auto clr = ui2.call("auth.clear_api_credentials");
    assert(clr && clr->getBool("ok"));
    assert(!std::filesystem::exists(tmp_dir / "telegram_api.json"));
    auto st_cleared = ui2.call("auth.get_state");
    assert(st_cleared && st_cleared->get("result").getString("state") == "wait_api_credentials");

    ui2.disconnect();
    app2.stop();
    std::filesystem::remove_all(tmp_dir);
    std::printf("test_engine_ipc_e2e: OK\n");
    return 0;
}
