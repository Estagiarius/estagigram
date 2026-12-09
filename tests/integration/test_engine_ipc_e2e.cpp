#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/IpcClientSync.hpp"
#include "estagigram/core/IpcFraming.hpp"
#include "estagigram/engine/EngineApp.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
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

    // 1. Conexao IPC autenticada UI + Hub Card
    IpcClientSync ui;
    assert(ui.connectAndAuth("127.0.0.1", app.ipcPort(), app.ipcToken(), "ui"));

    // Conexao com token invalido deve falhar (TC-UNIT-SEC-01)
    IpcClientSync intruder;
    assert(!intruder.connectAndAuth("127.0.0.1", app.ipcPort(), "token-falso", "ui"));

    // 2. Fluxo de Login + 2FA via MockTelegramBackend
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

    // 5. Edicao + busca local FTS4 + busca global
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

    // Chat 1003 deve ter sido marcado como lido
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
    std::filesystem::remove_all(tmp_dir);
    std::printf("test_engine_ipc_e2e: OK\n");
    return 0;
}
