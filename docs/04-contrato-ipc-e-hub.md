# Fase 2 — Contrato IPC (`estagigram` ↔ `estagigramd`) e Integração BlackBerry Hub

## 1. Protocolo de Transporte IPC (Loopback TCP Autenticado)

Como `libestagigram.so` (`Qt 4.8 / Cascades`) e `estagigramd` (`C++20 / TDLib`) executam em processos isolados dentro do mesmo sandbox `.bar`, toda a comunicação assíncrona ocorre via **socket TCP em `127.0.0.1`** com porta efêmera alocada pelo daemon e autenticada por segredo local.

### 1.1 Descoberta e Segurança (`data/engine.json`)
Ao subir, o `estagigramd` sorteia um token aleatório de 256 bits (`auth_token`) e grava atomicamente (arquivo temporário + `rename`) o arquivo `data/engine.json` com permissão `0600`:

```json
{
  "pid": 18432,
  "host": "127.0.0.1",
  "port": 49821,
  "protocol_version": 1,
  "token": "9f8c...64_hex_chars"
}
```

### 1.2 Enquadramento Binário (*Wire Framing*)
Cada quadro transmitido no socket segue o formato:
- **4 bytes (`uint32_be`)**: tamanho `N` do payload em bytes (`1 <= N <= 4_194_304`).
- **`N` bytes**: objeto JSON codificado em UTF-8.

Conexões sem `auth.hello` válido nos primeiros **2.000 ms** são encerradas pelo daemon (`RNF-06`).

### 1.3 Envelope Padrão de Mensagens

**Requisição (UI / Hub Card → Engine):**
```json
{
  "id": "req-0042",
  "type": "command",
  "method": "messages.send",
  "params": {
    "chat_id": 123456789,
    "client_uuid": "a1b2c3d4",
    "text": "Olá **BlackBerry Q5**!",
    "reply_to_msg_id": 0
  }
}
```

**Resposta Síncrona/Assíncrona Correlacionada (Engine → UI / Card):**
```json
{
  "id": "req-0042",
  "type": "response",
  "ok": true,
  "result": {
    "local_msg_id": -1001,
    "status": "sending"
  }
}
```

**Erro Padronizado:**
```json
{
  "id": "req-0042",
  "type": "response",
  "ok": false,
  "error": {
    "code": "FLOOD_WAIT",
    "retry_after_sec": 18,
    "message": "Limite temporário da API Telegram; aguardando 18s."
  }
}
```

**Evento Push Unidirecional (Engine → Clientes Conectados):**
```json
{
  "type": "event",
  "event": "message.updated",
  "payload": {
    "chat_id": 123456789,
    "local_msg_id": -1001,
    "msg_id": 88210,
    "send_state": "sent"
  }
}
```

---

## 2. Catálogo de Comandos e Eventos IPC

### 2.1 Comandos (`method`)

| Domínio | Métodos | Descrição e Requisitos Associados |
| :--- | :--- | :--- |
| **Conexão** | `auth.hello`, `engine.ping`, `engine.status` | Handshake do cliente (`role: "ui"` ou `"hub_card"`), heartbeat e métricas de memória/rede (`RNF-06`). |
| **Autenticação** | `auth.get_state`, `auth.set_api_credentials`, `auth.clear_api_credentials`, `auth.set_phone`, `auth.check_code`, `auth.resend_code`, `auth.check_password`, `auth.logout` | Configuração única de `api_id`/`api_hash` em runtime (Caminho B), consulta estendida de estado (`state`, `api_id`, `api_credentials_configured`, `api_credentials_embedded`, `phone`, `use_test_dc`), fluxo de login SMS/sessão, 2FA SRP e logout seguro (`RF-01`, `RF-02`). |
| **Chats e Pastas** | `chats.list`, `chats.get`, `chats.peek`, `chats.pin`, `chats.mute`, `chats.mark_read`, `folders.list` | Paginação da lista de conversas, pastas configuradas, fixar/silenciar e leitura rápida para Cards (`RF-03`, `RF-04`, `RF-16`). |
| **Mensagens** | `messages.history`, `messages.send`, `messages.edit`, `messages.delete`, `messages.forward`, `messages.mark_read` | Lazy loading de histórico, envio com entidades/reply, edição, exclusão (`for_everyone: bool`) e encaminhamento (`RF-05`, `RF-06`, `RF-07`, `RNF-07`). |
| **Mídia & Voz** | `media.download`, `media.cancel`, `media.send_photo`, `media.send_document`, `media.send_video`, `voice.send_wav` | Download sob demanda, codificação WAV → `.ogg/Opus` no engine, decodificação `.ogg/Opus` e `.webp` (`RF-08`, `RF-09`, `RF-13`). |
| **Busca** | `search.local`, `search.global`, `search.in_chat`, `contacts.list` | Busca offline via `FTS4` + busca global `@username`/canais/mensagens na TDLib (`RF-10`). |
| **Hub** | `hub.quick_reply`, `hub.sync_item`, `hub.dismiss` | Envio direto pelo `HubQuickReplyCard`, marcação de lido e atualização do item no Hub (`RF-11`). |
| **Rede & Gestão** | `proxy.list`, `proxy.upsert`, `proxy.enable`, `proxy.test`, `storage.stats`, `storage.set_dir`, `storage.clear_cache`, `settings.set_power_mode` | Proxies SOCKS5/MTProto, escolha interno/microSD, limpeza LRU manual e perfil de bateria do headless (`RF-14`, `RF-15`, `RNF-03`, `RNF-04`). |

### 2.2 Eventos Push (`event`)

| Evento | Gatilho | Uso na UI / Active Frame / Cards |
| :--- | :--- | :--- |
| `auth.state_changed` | Transições TDLib (`wait_api_credentials`, `wait_phone`, `wait_code`, `wait_password`, `ready`, `closed`) | Alterna etapas de `LoginPage` (setup Caminho B, telefone, código, 2FA) e `ChatListPage`. |
| `auth.error` | Falha de credenciais/login na TDLib (ex.: `API_ID_INVALID`, código inválido, erro de senha) | Exibe mensagem de erro na `LoginPage` e reabre ajuste de API quando aplicável. |
| `chat.updated` | Nova última mensagem, alteração de `unread_count`, `is_pinned`, `is_muted` | Reordena `ChatListModel` e atualiza `ActiveFrame`. |
| `folders.updated` | Atualização de filtros/pastas do usuário | Atualiza abas em `ChatListPage`. |
| `message.added` / `message.updated` / `message.deleted` | Recebimento em tempo real, confirmação de envio (`sent`/`read`), edição/exclusão remota | Atualiza `MessageListModel` da conversa aberta. |
| `messages.history_updated` | Resposta assíncrona de histórico remoto (`getChatHistory` em paginação antiga) | Dispara merge incremental de mensagens antigas em `MessageListModel`. |
| `media.progress` / `media.ready` | Progresso de download/upload ou conclusão de conversão Opus/WebP/miniatura | Atualiza barra de progresso e renderiza imagem/sticker/áudio. |
| `network.state_changed` | Mudança de conectividade (`offline`, `connecting`, `updating`, `ready`) ou `FLOOD_WAIT` | Banner de status na UI e política de reconexão. |
| `engine.power_mode_changed` | Alteração entre `realtime`, `eco` e `on_demand` | Sincroniza estado em `SettingsPage`. |

---

## 3. Integração Nativa com o BlackBerry Hub (UDS + Resposta Rápida)

### 3.1 Carregamento Dinâmico do UDS no `estagigramd`
Para evitar que `libunifieddatasourcec.so` arraste dependências `QtCore`/`QtGui` (Qt 4.8) para o espaço de endereçamento C++20 (`libc++`) do `estagigramd` ([ADR-004](01-escopo-e-decisoes.md#adr-004--integração-profunda-com-blackberry-hub-uds--cascades-cards-de-resposta-rápida)), o módulo `engine/hub/HubUdsClient` carrega a biblioteca sob demanda via `dlopen("libunifieddatasourcec.so", RTLD_LAZY)` e resolve apenas os símbolos C necessários:

- Ciclo de vida: `uds_init`, `uds_close`, `uds_register_client`, `uds_get_service_status`.
- Conta: `uds_account_data_create/destroy`, `uds_account_data_set_{id,name,description,icon,target_name,supports_compose,type}`, `uds_account_added`, `uds_account_updated`, `uds_account_removed`.
- Ações de contexto: `uds_item_action_data_create/destroy`, `uds_item_action_data_set_{action,target,type,title,image_source,mime_type,placement,context_mask}`, `uds_register_item_context_action`.
- Itens do Hub: `uds_inbox_item_data_create/destroy`, `uds_inbox_item_data_set_*`, `uds_item_added`, `uds_item_updated`, `uds_item_removed`.

Se `uds_get_service_status()` indicar reinício do serviço Hub do sistema, o cliente executa automaticamente nova sequência `uds_init` + `uds_register_client` + registro de conta/ações.

### 3.2 Registro da Conta e Ações no Hub

| Parâmetro UDS | Valor Definido |
| :--- | :--- |
| **Account ID (`uds_account_key_t`)** | Identificador numérico estável (`0x45535447` = `"ESTG"` / `1163088967`) |
| **Nome / Descrição** | `"Estagigram"` / `"Telegram"` |
| **Tipo (`UDS_ACCOUNT_TYPE_IM`)** | Mensageria instantânea |
| **`supports_compose`** | `true` (habilita compor nova mensagem direto do menu do Hub) |
| **Target padrão da conta** | `com.estagiarius.estagigram.service` (para `MARKPRIORREAD` em background) |
| **MIME Type dos itens** | `application/vnd.estagiarius.estagigram.chat` |
| **Ícones Públicos (`res_hub/`)** | `hub_account.png`, `hub_unread.png`, `hub_read.png`, `action_reply.png`, `action_markread.png`, `action_markunread.png` |

**Ações Registradas por Item no Hub:**

| Ação | `target` | Tipo de Target | `placement` | Comportamento |
| :--- | :--- | :--- | :--- | :--- |
| `com.estagiarius.estagigram.QUICK_REPLY` | `com.estagiarius.estagigram.card.reply` | `card.composer` | `UDS_PLACEMENT_BAR` | Abre card compacto de **Resposta Rápida** sobreposto ao Hub com foco direto no teclado QWERTY (`Enter` envia e fecha o card). |
| `com.estagiarius.estagigram.MARKREAD` | `com.estagiarius.estagigram.service` | `application.headless` | `UDS_PLACEMENT_OVERFLOW` (`mask = 1`) | Marca chat como lido no Telegram sem abrir interface (`viewMessages`). |
| `com.estagiarius.estagigram.MARKUNREAD` | `com.estagiarius.estagigram.service` | `application.headless` | `UDS_PLACEMENT_OVERFLOW` (`mask = 2`) | Marca chat como não lido localmente/servidor. |
| `bb.action.VIEW` / `bb.action.OPEN` (toque no item) | `com.estagiarius.estagigram.card.chat` (ou app principal configurável) | `card.previewer` / `application` | Nativo do Hub | Abre o **Card de Conversa no Hub** exibindo as mensagens recentes + campo de resposta inline, com botão "Abrir no Estagigram" para conversa completa. |
| `bb.action.COMPOSE` | `com.estagiarius.estagigram.card.compose` | `card.composer` | Nativo do Hub | Seleciona contato/chat e envia nova mensagem sem sair do Hub. |
| `bb.action.DELETE` | `com.estagiarius.estagigram.service` | `application.headless` | Nativo do Hub | Remove o item do Hub (sem apagar histórico do servidor Telegram). |

### 3.3 Contrato dos Cards do BlackBerry Hub (`InvokeManager`)

1. **`com.estagiarius.estagigram.card.reply` (`HubQuickReplyCard.qml` — Resposta Rápida):**
   - Recebe `InvokeRequest` com `uri = "pim:application/vnd.estagiarius.estagigram.chat"` e `data` JSON contendo `sourceId` (mapeado em `hub_sync_state` para `chat_id`).
   - Conecta ao `estagigramd` via `data/engine.json` (`role: "hub_card"`), solicita `chats.peek(chat_id, limit=3)` para mostrar remetente + última mensagem como contexto.
   - Coloca foco imediato (`requestFocus()`) no campo de resposta para digitação direta no teclado QWERTY do Q5.
   - Ao acionar **Enviar** (ou `Enter`), envia `hub.quick_reply(chat_id, text, mark_read=true)`, aguarda confirmação de enfileiramento/envio e fecha o card via `InvokeManager::sendCardDone(CardDoneMessage)`.
   - Botão **Abrir Chat** fecha o card solicitando abertura do app principal diretamente na conversa.

2. **`com.estagiarius.estagigram.card.chat` (`HubChatCard.qml` — Card de Visualização + Resposta Contínua):**
   - Invocado ao tocar em uma entrada no BlackBerry Hub (`bb.action.VIEW` / `bb.action.OPEN`).
   - Exibe as últimas 20 mensagens do chat (com rolagem e formatação), marca o item como lido automaticamente após exibição e mantém barra inferior de resposta contínua dentro do próprio card do Hub.
   - Um botão na Action Bar permite promover para o aplicativo completo (`Estagigram`) para enviar arquivos, áudio ou navegar em histórico antigo.

3. **`com.estagiarius.estagigram.card.compose` (`HubComposeCard.qml` — Nova Mensagem pelo Hub):**
   - Invocado por `bb.action.COMPOSE` a partir da lista da conta Estagigram no Hub.
   - Exibe campo de busca incremental de chats/contatos + campo de texto e botão de envio com fechamento automático via `sendCardDone()`.

### 3.4 Notificações Nativas e LED do BlackBerry Q5
- Para mensagens recebidas em chats não silenciados (`is_muted = 0`) enquanto a UI estiver em background/fechada, o `estagigramd` emite `bb::platform::Notification` (ou equivalente libnotify QNX) respeitando as configurações nativas de perfil de som/vibração/LED do sistema BB10 (`access_notify_settings_control`), além de atualizar o item correspondente no UDS para manter sincronia com o Hub e a tela de bloqueio.
