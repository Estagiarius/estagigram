#include "estagigram/core/Database.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>

using namespace estagigram::core;

int main() {
    auto tmp_dir = std::filesystem::temp_directory_path() / "estagigram_test_db";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    std::string db_path = (tmp_dir / "estagigram.db").string();

    Database db;
    std::string err;
    assert(db.open(db_path, &err) && err.empty());

    // TC-UNIT-DB-01 / DB-02: chats ordenados por fixado + sort_order + ActiveFrameSummary
    Chat c1;
    c1.chat_id = 101;
    c1.chat_type = "private";
    c1.title = "Alice";
    c1.is_pinned = false;
    c1.unread_count = 2;
    c1.last_msg_date = 200;
    c1.sort_order = 200;
    c1.last_msg_preview = "Oi tudo bem";
    assert(db.upsertChat(c1));

    Chat c2;
    c2.chat_id = 102;
    c2.chat_type = "supergroup";
    c2.title = "BB10 Q5 Devs";
    c2.is_pinned = true;
    c2.is_muted = true;
    c2.unread_count = 5;
    c2.last_msg_date = 100;
    c2.sort_order = 100;
    c2.last_msg_preview = "Kernel OK";
    assert(db.upsertChat(c2));

    auto chats = db.listChats(0, 20, 0);
    assert(chats.size() == 2);
    assert(chats[0].chat_id == 102); // fixado no topo mesmo com data menor
    assert(chats[1].chat_id == 101);

    auto summary = db.computeActiveFrameSummary();
    assert(summary.total_unread == 7);
    assert(summary.private_unread == 2);
    assert(summary.group_unread == 5);
    assert(summary.last_chat_title == "Alice");

    // TC-UNIT-DB-04: Pastas de chats
    ChatFolder f;
    f.folder_id = 7;
    f.title = "Projetos";
    f.sort_index = 1;
    assert(db.upsertFolder(f));
    assert(db.setFolderChats(7, {102}));
    auto folder_chats = db.listChats(7, 20, 0);
    assert(folder_chats.size() == 1 && folder_chats[0].chat_id == 102);

    // TC-UNIT-DB-03 & TC-UNIT-FTS-01: Mensagens, lazy loading, triggers FTS4 (insert, update, delete)
    for (int i = 1; i <= 5; ++i) {
        Message m;
        m.chat_id = 101;
        m.msg_id = i * 10;
        m.sender_id = 55;
        m.sender_name = "Alice";
        m.text_plain = (i == 3) ? "BlackBerry Q5 Cascades nativo" : ("Mensagem numero " + std::to_string(i));
        m.created_at = 1000 + i;
        assert(db.upsertMessage(m));
    }

    auto page1 = db.listMessages(101, 0, 2);
    assert(page1.size() == 2 && page1[0].msg_id == 40 && page1[1].msg_id == 50);
    auto page2 = db.listMessages(101, 40, 2);
    assert(page2.size() == 2 && page2[0].msg_id == 20 && page2[1].msg_id == 30);

    auto fts1 = db.searchMessagesFts("BlackBerry", 0, 10);
    assert(fts1.size() == 1 && fts1[0].msg_id == 30);

    assert(db.updateMessageText(101, 30, "Estagigram editado com sucesso", "[]", 2000));
    assert(db.searchMessagesFts("BlackBerry", 0, 10).empty());
    auto fts2 = db.searchMessagesFts("Estagigram", 0, 10);
    assert(fts2.size() == 1 && fts2[0].msg_id == 30);

    assert(db.deleteMessages(101, {30}));
    assert(db.searchMessagesFts("Estagigram", 0, 10).empty());

    // TC-UNIT-DB-05: Logout wipe limpa dados mantendo configuracoes
    assert(db.setSetting("theme_mode", "bright"));
    assert(db.wipeSessionData());
    assert(db.listChats().empty());
    assert(db.getSettingOr("theme_mode", "") == "bright");

    db.close();
    std::filesystem::remove_all(tmp_dir);
    std::printf("test_database_and_fts4: OK\n");
    return 0;
}
