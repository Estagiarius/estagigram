#include "estagigram/core/HubMapper.hpp"
#include "estagigram/core/ShortcutRouter.hpp"

#include <cassert>
#include <cstdio>

using namespace estagigram::core;

int main() {
    // 1. Atalhos QWERTY Q5 (TC-UNIT-KEYS-01)
    KeyEventInfo ev;
    ev.screen = ShortcutScreen::ChatList;
    ev.text_input_focused = false;

    ev.key_code = 'T';
    assert(ShortcutRouter::route(ev) == ShortcutAction::ScrollTop);
    ev.key_code = 'b';
    assert(ShortcutRouter::route(ev) == ShortcutAction::ScrollBottom);
    ev.key_code = 'S';
    assert(ShortcutRouter::route(ev) == ShortcutAction::OpenSearch);
    ev.key_code = 'p';
    assert(ShortcutRouter::route(ev) == ShortcutAction::NextFolder);
    ev.key_code = ShortcutRouter::kKeyReturn;
    assert(ShortcutRouter::route(ev) == ShortcutAction::OpenSelectedChat);

    // Na conversa sem foco no compositor: R, E, F, Del funcionam
    ev.screen = ShortcutScreen::Conversation;
    ev.key_code = 'R';
    assert(ShortcutRouter::route(ev) == ShortcutAction::ReplySelected);
    ev.key_code = 'E';
    assert(ShortcutRouter::route(ev) == ShortcutAction::EditSelected);
    ev.key_code = 'F';
    assert(ShortcutRouter::route(ev) == ShortcutAction::ForwardSelected);
    ev.key_code = ShortcutRouter::kKeyDelete;
    assert(ShortcutRouter::route(ev) == ShortcutAction::DeleteSelected);

    // Com foco no compositor: letras nao podem disparar atalho!
    ev.text_input_focused = true;
    ev.key_code = 'R';
    assert(ShortcutRouter::route(ev) == ShortcutAction::None);
    ev.key_code = ShortcutRouter::kKeyBackspace;
    assert(ShortcutRouter::route(ev) == ShortcutAction::None);

    // Enter vs Shift+Enter
    ev.key_code = ShortcutRouter::kKeyReturn;
    ev.enter_sends = true;
    ev.shift_pressed = false;
    assert(ShortcutRouter::route(ev) == ShortcutAction::SendMessage);
    ev.shift_pressed = true;
    assert(ShortcutRouter::route(ev) == ShortcutAction::InsertNewline);

    // HubQuickReplyCard tambem envia com Enter
    ev.screen = ShortcutScreen::QuickReplyCard;
    ev.shift_pressed = false;
    assert(ShortcutRouter::route(ev) == ShortcutAction::SendMessage);

    // 2. HubMapper (TC-UNIT-HUB-01)
    std::string sid = HubMapper::makeSourceId(-100123456);
    assert(sid == "estg_chat_-100123456");
    auto cid = HubMapper::parseChatIdFromSourceId(sid);
    assert(cid.has_value() && *cid == -100123456);

    auto cid2 = HubMapper::parseChatIdFromInvokePayload(
        "pim:application/vnd.estagiarius.estagigram.chat?source=estg_chat_42",
        "{\"sourceId\":\"estg_chat_42\"}");
    assert(cid2.has_value() && *cid2 == 42);

    assert(HubMapper::contextMaskForUnreadCount(3) == 1U);
    assert(HubMapper::contextMaskForUnreadCount(0) == 2U);

    std::printf("test_shortcuts_and_hub: OK\n");
    return 0;
}
