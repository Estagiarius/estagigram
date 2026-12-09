#include "estagigram/core/Database.hpp"
#include "estagigram/core/EntityFormatter.hpp"
#include "estagigram/core/OutboxManager.hpp"
#include "estagigram/core/RetryPolicy.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>

using namespace estagigram::core;

int main() {
    // TC-UNIT-FMT-01: Entidades, escapamento HTML, links e fallback
    auto fmt = EntityFormatter::parseMarkdown(
        "Veja **aviso** e __italico__ com `codigo` e [site](https://telegram.org) e <tag> https://bb10.dev");
    assert(fmt.text_plain.find("aviso") != std::string::npos);
    assert(fmt.entities.size() >= 5);

    std::string html = EntityFormatter::toCascadesHtml(fmt.text_plain, fmt.entities);
    assert(html.find("<b>aviso</b>") != std::string::npos);
    assert(html.find("<i>italico</i>") != std::string::npos);
    assert(html.find("<tt>codigo</tt>") != std::string::npos);
    assert(html.find("<a href=\"https://telegram.org\">site</a>") != std::string::npos);
    assert(html.find("&lt;tag&gt;") != std::string::npos);
    assert(EntityFormatter::unsupportedFallbackText().find("Mensagem não suportada") != std::string::npos);

    auto round = EntityFormatter::deserializeEntitiesJson(EntityFormatter::serializeEntitiesJson(fmt.entities));
    assert(round.size() == fmt.entities.size());

    // TC-UNIT-NET-02: Backoff exponencial com teto e FLOOD_WAIT
    std::int64_t d0 = RetryPolicy::computeBackoffMs(0, 7);
    std::int64_t d3 = RetryPolicy::computeBackoffMs(3, 7);
    std::int64_t d20 = RetryPolicy::computeBackoffMs(20, 7);
    assert(d0 >= 1000 && d0 <= 1250);
    assert(d3 >= 8000 && d3 <= 10000);
    assert(d20 == RetryPolicy::kMaxDelayMs);
    assert(RetryPolicy::scheduleFloodWaitSec(1000, 17) == 1017);

    // TC-UNIT-OUTBOX-01 / OUTBOX-02 / TC-UNIT-NET-01
    auto tmp_dir = std::filesystem::temp_directory_path() / "estagigram_test_outbox";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    std::string db_path = (tmp_dir / "outbox.db").string();

    Database db;
    assert(db.open(db_path));

    Chat c;
    c.chat_id = 500;
    c.chat_type = "private";
    c.title = "Offline Peer";
    assert(db.upsertChat(c));

    ProxyConfig p;
    p.proxy_id = 1;
    p.server = "127.0.0.1";
    p.port = 1080;
    p.proxy_type = "socks5";
    p.is_enabled = true;
    assert(db.upsertProxy(p));
    assert(db.listProxies().size() == 1);

    OutboxManager ob(db);
    OutboxItem it1;
    it1.client_uuid = "uuid-1";
    it1.chat_id = 500;
    it1.action_type = "send_text";
    it1.payload_json = "{\"text_plain\":\"primeira\"}";
    it1.created_at = 100;
    assert(ob.enqueue(it1));

    OutboxItem it2;
    it2.client_uuid = "uuid-2";
    it2.chat_id = 500;
    it2.action_type = "send_text";
    it2.payload_json = "{\"text_plain\":\"segunda\"}";
    it2.created_at = 101;
    assert(ob.enqueue(it2));

    auto due = ob.dueItems(200, 10);
    assert(due.size() == 2 && due[0].client_uuid == "uuid-1" && due[1].client_uuid == "uuid-2");

    // Simula reinicio recuperando itens in_flight -> pending
    assert(ob.recoverInFlight() == 2);
    due = ob.dueItems(200, 10);
    assert(due.size() == 2);

    // Simula FLOOD_WAIT de 15s no item 1
    assert(ob.markFloodWait(due[0], 200, 15));
    assert(ob.markCompleted(due[1].client_uuid));

    // Antes de 215s, dueItems nao deve liberar it1
    assert(ob.dueItems(210, 10).empty());
    auto due_after = ob.dueItems(215, 10);
    assert(due_after.size() == 1 && due_after[0].client_uuid == "uuid-1");

    db.close();
    std::filesystem::remove_all(tmp_dir);
    std::printf("test_entities_and_retry: OK\n");
    return 0;
}
