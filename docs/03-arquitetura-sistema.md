# Fase 2 — Arquitetura de Software e Projeto Detalhado (HLD / LLD)

## 1. Visão Arquitetural de Processos (BlackBerry 10)

O **Estagigram** é empacotado em um único arquivo `.bar` compartilhando o mesmo sandbox de aplicação, dividido em **dois executáveis nativos QNX** com runtimes C++ isolados (conforme [ADR-001](01-escopo-e-decisoes.md#adr-001--motor-telegram-tdlib-em-processo-daemon-separado-estagigramd) e [ADR-003](01-escopo-e-decisoes.md#adr-003--toolchain-em-container-docker-bb10-bb10-cxx20--build-nativo-host-linux)) e um **núcleo portável (`core/`)** testado nativamente no Linux `x86_64`.

```mermaid
flowchart TD
    UI["libestagigram.so (UI Cascades / Qt 4.8 / C++11)"]
    CARDS["Cascades Hub Cards (Quick Reply / Preview / Compose)"]
    HUB["BlackBerry Hub Nativo e Notificacoes LED"]
    IPC["IPC Loopback TCP 127.0.0.1 + Token 256-bit"]
    ENG["estagigramd (Headless Qnx/Elf / C++20 / TDLib)"]
    UDS["libunifieddatasourcec.so (via dlopen)"]
    DB["data/estagigram.db (SQLite 3 WAL + FTS4)"]
    CACHE["Cache de Midia (Interno ou microSD)"]
    TG["Servidores Telegram (MTProto 2.0 / OpenSSL 3.x)"]

    UI <--> IPC
    CARDS <--> IPC
    IPC <--> ENG
    ENG --> UDS
    UDS --> HUB
    HUB -->|Invoke bb.action / QUICK_REPLY| CARDS
    HUB -->|Invoke OPEN / VIEW| UI
    HUB -->|Invoke MARKREAD / DELETE| ENG
    UI -->|Leitura rapida| DB
    ENG -->|Escrita transacional| DB
    UI <--> CACHE
    ENG <--> CACHE
    ENG <--> TG
```

### 1.1 Separação de Responsabilidades por Processo

| Componente | ABI / Runtime | Responsabilidades |
| :--- | :--- | :--- |
| **`libestagigram.so`** (Entry Point `Estagigram`, `Qnx/Cascades`) | Clang + Dinkumware (`libcpp.so`), Qt 4.8.6, Cascades 1.4 | Renderização QML 720×720, `AsyncDataModel` C++ para `ListView`, atalhos QWERTY, `ActiveFrame`, `MediaPlayer` (`mm-renderer`), `AudioRecorder`, `FilePicker`, **Hub Cards** (`card.composer` / `card.previewer`) e leitura direta do SQLite local no *cold start*. **Não realiza rede nem criptografia MTProto.** |
| **`estagigramd`** (Entry Point `EstagigramService`, `Qnx/Elf` headless) | `bb10-clang++` C++20 + LLVM `libc++` estática | Handshake BPS Navigator (< 6 s), ciclo de vida da TDLib, conexão MTProto 2.0 via OpenSSL 3.x estático isolado, proxy SOCKS5/MTProto, `outbox_queue`, cache LRU, transcodificação `libopus`/`libogg` e `libwebp`, redimensionamento de miniaturas, gravação em SQLite WAL, notificações/LED e cliente UDS do BlackBerry Hub (`dlopen`). |
| **`core/`** (Biblioteca estática compartilhada) | C++ portável (compilável tanto com `g++` Linux quanto com `bb10-clang++` e `bb10-c++`) | Contrato JSON IPC, esquema e repositórios SQLite, motor de cache LRU, fila offline `outbox`, cálculo de *backoff* exponencial + `FLOOD_WAIT`, parser/serializador de entidades de texto e fallback seguro de objetos desconhecidos. |

---

## 2. Fluxos Principais (Diagramas de Sequência)

### 2.1 Inicialização Rápida (*Cold Start* ≤ 3 s) e Handshake Headless
Para cumprir o **RNF-01** no Snapdragon S4 dual-core, a interface não espera o `estagigramd` nem a TDLib sincronizarem com a rede: ela lê o cache SQLite local imediatamente e recebe atualizações incrementais assim que o canal IPC autentica.

```mermaid
sequenceDiagram
    participant QNX as "BlackBerry OS Launcher"
    participant UI as "libestagigram.so (UI)"
    participant DB as "SQLite WAL (estagigram.db)"
    participant SVC as "estagigramd (Headless)"
    participant BPS as "QNX BPS Navigator"

    QNX->>UI: "Carrega libestagigram.so via /bin/cascades"
    UI->>DB: "Abre leitura WAL e carrega top 30 chats"
    DB-->>UI: "Lista de chats em < 400 ms"
    UI-->>QNX: "Renderiza ChatListPage (Cold Start <= 3 s)"
    UI->>SVC: "Invoke com.estagiarius.estagigram.START (se inativo)"
    SVC->>BPS: "bps_initialize() + navigator_request_events() (< 6 s)"
    SVC->>SVC: "Abre socket 127.0.0.1 e grava data/engine.json"
    UI->>SVC: "Conecta TCP + auth.hello(token)"
    SVC-->>UI: "auth.hello_ok + estado atual da TDLib"
```

### 2.2 Autenticação (Telefone, Código SMS/Telegram e 2FA SRP)

```mermaid
sequenceDiagram
    actor U as "Usuario no Q5"
    participant UI as "LoginPage.qml"
    participant SVC as "estagigramd"
    participant TD as "TDLib"

    U->>UI: "Informa numero +55..."
    UI->>SVC: "auth.set_phone(phone)"
    SVC->>TD: "setAuthenticationPhoneNumber"
    TD-->>SVC: "authorizationStateWaitCode"
    SVC-->>UI: "event: auth.state(wait_code)"
    U->>UI: "Digita codigo no QWERTY"
    UI->>SVC: "auth.check_code(code)"
    SVC->>TD: "checkAuthenticationCode"
    alt "Conta possui senha 2FA"
        TD-->>SVC: "authorizationStateWaitPassword(hint)"
        SVC-->>UI: "event: auth.state(wait_password, hint)"
        U->>UI: "Digita senha 2FA"
        UI->>SVC: "auth.check_password(pwd)"
        SVC->>TD: "checkAuthenticationPassword"
    end
    TD-->>SVC: "authorizationStateReady"
    SVC->>SVC: "Registra conta e historico inicial no Hub UDS"
    SVC-->>UI: "event: auth.state(ready)"
```

### 2.3 Notificação em Background e Resposta Rápida Direta pelo BlackBerry Hub

```mermaid
sequenceDiagram
    participant TG as "Telegram Server"
    participant SVC as "estagigramd"
    participant HUB as "BlackBerry Hub (UDS + LED)"
    participant CARD as "HubQuickReplyCard (Cascades Card)"
    actor U as "Usuario"

    TG-->>SVC: "updateNewMessage(chat_id, text)"
    SVC->>SVC: "Grava em SQLite WAL e atualiza hub_sync_state"
    SVC->>HUB: "uds_item_added/updated + bb::platform::Notification + LED"
    U->>HUB: "Seleciona item no Hub -> Acao Resposta Rapida"
    HUB->>CARD: "InvokeCard com.estagiarius.estagigram.QUICK_REPLY (pim:...)"
    CARD->>SVC: "IPC chats.peek(chat_id, limit=5)"
    SVC-->>CARD: "Ultimas mensagens + foco imediato no TextField"
    U->>CARD: "Digita resposta no teclado QWERTY e pressiona Enter"
    CARD->>SVC: "IPC hub.quick_reply(chat_id, text, mark_read=true)"
    SVC->>TG: "sendMessage + viewMessages"
    SVC->>HUB: "Atualiza item no Hub como lido/respondido"
    CARD-->>HUB: "InvokeManager::sendCardDone()"
```

### 2.4 Modo Offline, Fila `outbox_queue` e Reconexão com *Backoff* Exponencial

```mermaid
sequenceDiagram
    actor U as "Usuario"
    participant UI as "ConversationPage"
    participant DB as "SQLite (outbox_queue)"
    participant SVC as "estagigramd"
    participant TG as "Telegram"

    U->>UI: "Envia mensagem sem conexao"
    UI->>SVC: "IPC messages.send(client_uuid, chat_id, text)"
    SVC->>DB: "Insere mensagem local (sending) + outbox_queue (pending)"
    SVC-->>UI: "event: message.queued(local_id)"
    Note over SVC,TG: "Sem rede -> aguarda evento BPS netstatus ou backoff exponencial"
    TG-->>SVC: "Rede Wi-Fi/Celular restabelecida"
    SVC->>DB: "Busca itens pendentes na outbox_queue"
    SVC->>TG: "Envia em ordem FIFO (respeitando FLOOD_WAIT_X)"
    TG-->>SVC: "Confirmacao server msg_id"
    SVC->>DB: "Atualiza status=sent e remove da outbox_queue"
    SVC-->>UI: "event: message.sent(local_id, server_msg_id)"
```

---

## 3. Subsistema de Mídia, Áudio, Vídeo e Armazenamento

| Tipo de Mídia | Fluxo no Processo Engine (`estagigramd`) | Fluxo na UI (`libestagigram.so`) | Requisitos Cobertos |
| :--- | :--- | :--- | :--- |
| **Voz (Recepção)** | Baixa `.ogg` (Opus), decodifica com **`libopus` + `libogg`** para WAV PCM temporário no cache e calcula vetor de amplitude (*waveform*) de 32 barras. | Reproduz WAV via `bb::multimedia::MediaPlayer`; usa `ProximityController` para alternar saída entre alto-falante e `AUDIO_DEVICE_HANDSET` ao aproximar do rosto. | RF-09 |
| **Voz (Gravação)** | Recebe caminho do WAV gravado pela UI (`48 kHz`), codifica para **`.ogg` Opus** (`VOIP`/`AUDIO` 24–32 kbps) e envia via TDLib (`inputMessageVoiceNote`). | Grava via `bb::multimedia::AudioRecorder` com botão segurar/travar e atalho de teclado no compositor. | RF-09 |
| **Vídeo (MP4/H.264)** | Faz download progressivo ou completo do arquivo local; analisa átomos `mvhd`/`mehd` (`Mp4Probe`) para detectar MP4 fragmentado. | Exibe via `bb::multimedia::MediaPlayer` acoplado a `ForeignWindowControl` (decodificação H.264 por hardware no Snapdragon S4); ajusta proporção em `onVideoDimensionsChanged`; em MP4 fragmentado sem seek ou falha de codec, oferece botão "Abrir no player do sistema" (`bb.action.OPEN`). | RF-09, RT-4.3 |
| **Imagens (JPEG/PNG)** | Gera miniatura reduzida (máx. 512×512 px) no cache para listagem, preservando original apenas sob solicitação do usuário. | Exibe miniatura na bolha e imagem completa com zoom em `ImageViewerSheet.qml`; envio via `FilePicker` (`/accounts/1000/shared/photos`). | RF-08, RNF-02, RNF-03 |
| **Figurinhas WebP** | Decodifica figurinhas estáticas `.webp` via **`libwebp`** para PNG/RGBA em disco no cache de stickers para leitura rápida pelo Cascades `ImageView`. | Renderiza sticker sem borda de bolha na conversa e na prévia de resposta. | RF-13, RT-4.3 |
| **Documentos & Share** | Gerencia download para pasta configurada (Interno `/accounts/1000/shared/downloads/Estagigram` ou microSD `/accounts/1000/removable/sdcard/Estagigram`). | Seleciona qualquer arquivo via `FilePicker`; recebe arquivos/textos externos via `bb.action.SHARE` (`ShareTargetPage.qml`). | RF-08, RF-14 |

### 3.1 Política de Cache LRU e Limite de Armazenamento
- Mídias com download automático habilitado seguem limites conservadores por padrão (avatares e miniaturas ≤ 256 KB; sem auto-download de vídeos/documentos grandes).
- Toda gravação de mídia atualiza `media_cache.last_accessed_at`.
- Quando `SUM(size_bytes)` excede `cache_limit_mb` (configurável de 128 MB a 2048 MB; padrão 256 MB), o `CacheManager` remove arquivos não fixados (`is_pinned = 0`) por ordem crescente de `last_accessed_at` até atingir 85% do limite.

---

## 4. Estrutura Planejada do Repositório (Fase 3)

```text
Estagiarius/teste1/
├── CMakeLists.txt                  # Build raiz (host Linux + testes CTest)
├── bar-descriptor.xml              # Manifesto oficial BB10 com.estagiarius.estagigram
├── LICENSE                         # MPL-2.0
├── README.md
├── docs/                           # Documentação Cascata Fases 1-5
├── config/
│   └── telegram_api.cmake.example  # Modelo para API_ID / API_HASH fora do Git
├── core/                           # Biblioteca C++ portável (host + ARMv7)
│   ├── include/estagigram/core/
│   └── src/
├── engine/                         # Daemon estagigramd (C++20, TDLib, OpenSSL 3, UDS)
│   ├── CMakeLists.txt
│   ├── src/
│   └── hub/                        # HubUdsClient (dlopen libunifieddatasourcec.so)
├── ui/                             # Interface Cascades (Qt 4.8, C++11, QML 720x720)
│   ├── estagigram_ui.pro / CMakeLists.txt
│   ├── src/                        # ApplicationUI, Models, IPC Client, Media, Hub Cards
│   └── assets/                     # Telas QML, estilos claro/escuro, cover.qml, cards/
├── res_hub/                        # Ícones públicos para BlackBerry Hub (sem prefixo assets*)
├── packaging/
│   └── authman-rlimit/             # Documentação/integração do addon de 128 MiB root
├── docker/
│   └── Dockerfile.bb10             # Extensão opcional sobre ghcr.io/zsavajji/bb10-cxx20:latest
├── scripts/
│   ├── build-host.sh
│   ├── build-deps-bb10.sh
│   └── package-bar.sh
└── tests/
    ├── unit/                       # Testes unitários CTest do núcleo e modelos
    └── integration/                # Testes com mock TDLib, IPC e Test DC
```

---

## 5. Especificação do Manifesto BB10 (`bar-descriptor.xml`)

Configurações obrigatórias para geração do `.bar` na Fase 5:

- **Identificação:** `<id>com.estagiarius.estagigram</id>`, `<name>Estagigram</name>`, `<versionNumber>1.0.0</versionNumber>`.
- **Entry Points:**
  1. `Estagigram` (`<entryPointType>Qnx/Cascades</entryPointType>`): binário compartilhado `libestagigram.so`.
  2. `EstagigramService` (`<entryPointType>Qnx/Elf</entryPointType>`): executável headless `estagigramd` com `_sys_run_headless`, `_sys_headless_nostop`, `_sys_headless_xlarge`.
- **Invoke Targets (`<invoke-target>`):**
  1. `com.estagiarius.estagigram.service` (`application.headless`): ações `com.estagiarius.estagigram.START`, `bb.action.system.STARTED`, `bb.action.system.TIMER_FIRED`, `com.estagiarius.estagigram.MARKREAD`, `com.estagiarius.estagigram.MARKUNREAD`, `bb.action.MARKPRIORREAD`, `bb.action.DELETE` (`application/vnd.estagiarius.estagigram.chat`).
  2. `com.estagiarius.estagigram` (`application`): `bb.action.OPEN` / `bb.action.VIEW` para `pim:application/vnd.estagiarius.estagigram.chat` e `t.me` links; `bb.action.SHARE` para `*` (`file://`), `filelist/*` (`list://`) e `text/plain` (`data://local`).
  3. `com.estagiarius.estagigram.card.reply` (`card.composer`): ação `com.estagiarius.estagigram.QUICK_REPLY` (`pim:application/vnd.estagiarius.estagigram.chat`) — **Resposta Rápida sobreposta ao Hub**.
  4. `com.estagiarius.estagigram.card.chat` (`card.previewer`): ação `bb.action.VIEW` / `bb.action.OPEN` quando invocado como card de visualização dentro do Hub.
  5. `com.estagiarius.estagigram.card.compose` (`card.composer`): ação `bb.action.COMPOSE` para iniciar nova mensagem pelo Hub.
- **Permissões Declaradas (Seção 4.4 da ERS + Requisitos de Hub/Headless):**
  - Padrão: `access_internet`, `access_shared`, `run_when_backgrounded`, `post_notification`, `access_notify_settings_control`, `record_audio`, `play_audio`, `use_camera`, `access_pimdomain_contacts`, `access_pimdomain_messages`, `access_wifi_public`.
  - Sistema (`system="true"`): `run_native`, `_sys_run_headless`, `_sys_headless_nostop`, `_sys_headless_xlarge`, `_sys_access_pim_unified`.
- **Assets Públicos do Hub:** `<asset path="res_hub" public="true">res_hub</asset>`.
