# Fases 4 e 5 — Plano de Verificação, Testes e Empacotamento `.bar`

## 1. Estratégia de Verificação em Dois Níveis

Seguindo a separação arquitetural definida na Fase 2, a verificação do **Estagigram** é dividida em:
1. **Suíte Automatizada no Host Linux (`x86_64`, CTest)** — executada a cada mudança na Fase 3 e obrigatoriamente verde no **Gate 4**, sem necessidade de dispositivo físico.
2. **Aceitação em Hardware Real (BlackBerry Q5 / BB10 10.3.3 com root)** — validação final em campo após empacotamento do `.bar` não assinado na **Fase 5** (**Gate 5**).

---

## 2. Suíte Automatizada no Host Linux (Fase 4)

### 2.1 Testes Unitários (`tests/unit/`)

| Caso de Teste | Alvo (`core/` / `engine/`) | Cenário Validado | Requisitos |
| :--- | :--- | :--- | :--- |
| **`TC-UNIT-DB-01`** | `ChatRepository` | Paginação, ordenação `is_pinned DESC, sort_order DESC` e alternância de chats privados/grupos/canais. | RF-03, RNF-01 |
| **`TC-UNIT-DB-02`** | `ChatRepository` | Persistência de `unread_count`, `is_muted`, prévia truncada e contadores agregados para Active Frame. | RF-04, RF-12 |
| **`TC-UNIT-DB-03`** | `MessageRepository` | Carga incremental por janela (`before_msg_id`), transição `sending` → `sent` → `read`. | RF-07 |
| **`TC-UNIT-DB-04`** | `FolderRepository` | Associação N:N `chat_folder_items` e filtragem por pasta. | RF-16 |
| **`TC-UNIT-DB-05`** | `StorageCleanup` | Limpeza segura de sessão/cache no logout sem corromper estrutura do banco. | RF-02 |
| **`TC-UNIT-FTS-01`** | `SearchRepository` | Consultas `FTS4` após `INSERT`, `UPDATE` (edição) e `DELETE` em `messages` (triggers). | RF-10 |
| **`TC-UNIT-FMT-01`** | `EntityFormatter` | Conversão bidirecional entre entidades Telegram (`bold`, `italic`, `code`, `pre`, `text_url`) e marcação segura para UI + fallback de tipos desconhecidos. | RF-05, Seção 5 |
| **`TC-UNIT-MSG-01`** | `MessageActions` | Montagem de payloads de `reply`, `forward`, `edit` e `delete` (`for_everyone`). | RF-06 |
| **`TC-UNIT-OUTBOX-01`** | `OutboxQueue` | Enfileiramento offline, ordem FIFO preservada após reabertura do banco SQLite e reconciliação de `client_uuid`. | RNF-07 |
| **`TC-UNIT-OUTBOX-02`** | `RetryPolicy` | Respeito estrito a `FLOOD_WAIT_X` sem disparar múltiplas tentativas concorrentes. | RNF-04, RNF-07 |
| **`TC-UNIT-NET-01`** | `ProxyRepository` | Validação de configuração SOCKS5 e MTProto (porta 1..65535, segredo/credenciais). | RF-15 |
| **`TC-UNIT-NET-02`** | `RetryPolicy` | Cálculo de *backoff* exponencial com teto e *jitter* determinístico. | RNF-04 |
| **`TC-UNIT-CACHE-01..03`** | `CacheManager` | Gravação em diretório configurável (interno/microSD), limpeza manual e evicção LRU preservando `is_pinned = 1`. | RF-08, RF-14, RNF-03 |
| **`TC-UNIT-AUDIO-01`** | `OpusCodec` | Round-trip WAV 48 kHz → `.ogg/Opus` → PCM/WAV + cálculo de waveform (32 barras). | RF-09 |
| **`TC-UNIT-MP4-01`** | `Mp4Probe` | Leitura de duração em átomos `mvhd` e detecção de MP4 fragmentado (`moof`/`mvex`/`mehd`). | RF-09 |
| **`TC-UNIT-WEBP-01`** | `WebpDecoder` | Decodificação de sticker `.webp` estático com canal alfa preservado. | RF-13 |
| **`TC-UNIT-IMG-01`** | `ThumbScaler` | Redimensionamento de miniatura para ≤ 512×512 px mantendo proporção e baixo footprint. | RNF-02 |
| **`TC-UNIT-HUB-01`** | `HubMapper` | Mapeamento de `chat_id` ↔ `hub_source_id`, máscara leitura/não-lida e payload de `QUICK_REPLY`. | RF-11 |
| **`TC-UNIT-UI-01..04`** | `ModelLogic` | Lógica portável de atualização incremental dos modelos de chats, mensagens e contadores de Active Frame. | RF-03, RF-04, RF-07, RF-12 |
| **`TC-UNIT-KEYS-01`** | `ShortcutRouter` | Bloqueio de atalhos de letra única quando compositor tem foco; `Enter`/`Shift+Enter`. | RNF-05 |
| **`TC-UNIT-SEC-01`** | `IpcAuth` | Recusa de conexão sem token válido e rejeição de quadros inválidos/excedentes. | RNF-06 |
| **`TC-UNIT-TDLIB-01`** | `TdlibTranslator` (`TC_UNIT_TDLIB_TRANSLATOR`) | Tradução bidirecional de JSON TDLib `v1.8.71` (`setTdlibParameters`, entidades UTF-16, wrappers `inputPhoto`/`Video`/`Document`/`VoiceNote`, waveform 5-bit, `FLOOD_WAIT_X`, `wait_api_credentials`). | RF-01..RF-16 |

### 2.2 Testes de Integração (`tests/integration/`)
- **`TC-INT-IPC-01` / `TC-INT-IPC-02` / `TC_INT_ENGINE_IPC_E2E`:** Cliente e servidor IPC reais sobre loopback `127.0.0.1` validando handshake `auth.hello`, fluxo completo **Caminho B** (`wait_api_credentials` -> `auth.set_api_credentials` -> persistência `0600` em `telegram_api.json` -> restauração após reinício), erro `API_ID_INVALID`, `media.download`, eventos push e comando `hub.quick_reply`.
- **`TC-INT-TDLIB-01`:** Máquina de estados e tradutor TDLib validados contra eventos JSON assíncronos simulados (login, 2FA, recebimento, edição, deleção, pastas e troca de rede).
- **`TC-INT-AUTH-01..02`, `TC-INT-MSG-01..03`, `TC-INT-MEDIA-01`, `TC-INT-SEARCH-01`, `TC-INT-NET-01`, `TC-INT-FOLDERS-01`:** Suíte opcional parametrizada via `ESTAGIGRAM_USE_TEST_DC=1` para validação ponta a ponta no **Telegram Test DC** quando `ESTAGIGRAM_API_ID` / `ESTAGIGRAM_API_HASH` estiverem definidos.

---

## 3. Pipeline de Cross-Compilação e Empacotamento `.bar` (Fase 5)

### 3.1 Ambiente de Build ARMv7 (`ghcr.io/zsavajji/bb10-cxx20:latest`)
O script de empacotamento executa dentro do container Docker (`linux/amd64`):
1. **Dependências estáticas ARMv7 (`estagigramd`):**
   - Compilar com `bb10-clang` / `bb10-clang++`: `zlib`, `OpenSSL 3.x` (`-fvisibility=hidden`), `sqlite3` (com `-DSQLITE_ENABLE_FTS4`), `libogg`, `libopus`, `libwebp`, `TDLib` (`armle-v7` usando etapa prévia de geração de código nativa no host via `gperf`).
2. **Engine Headless (`estagigramd`):**
   - Compilar com `/opt/bb10-cxx20/share/bb10-cxx20.cmake` (`-std=gnu++20`), linkando `libc++` estática, `TDLib`, `OpenSSL 3.x`, codecs, `-lbps`, `-lsocket` e `dlopen` para UDS (sem linkar Qt4).
3. **UI Cascades (`libestagigram.so`):**
   - Compilar com `/opt/bb10-toolchain.cmake` (`bb10-c++`, `BB10Qt4.cmake`, `moc` Qt 4.8.6), linkando `-lbbcascades -lbbplatform -lbbmultimedia -lbbsystem -lbbdevice -lbps -lQtCore -lQtDeclarative -lQtSql -lQtNetwork`.
4. **Geração de Ícones e Empacotamento:**
   - Gerar PNGs (Cascades não aceita SVG em runtime) para app (`86×86`, `90×90`, `96×96`, `110×110`), splash (`720×720`) e Hub (`res_hub/*.png`).
   - Validar projeto e manifesto (`TC-PKG-01`): verificar `bar-descriptor.xml`, permissões, entry points e ausência de colisões `assets*`.
   - Empacotar `.bar` não assinado:
     ```sh
     blackberry-nativepackager -package build/bb10/com.estagiarius.estagigram.bar \
         -configuration Device-Release -devMode bar-descriptor.xml
     ```

### 3.2 Instalação e Addon Opcional de Memória no BlackBerry Q5 (Root)
1. **Sideload do `.bar`:** Instalar via **Sachesi**, **bbinstaller**, **DDPB** ou **blackberry-deploy** com Modo de Desenvolvedor ativo ou via transporte root.
2. **Addon `authman-rlimit` (Recomendado para margem folgada de RAM no Headless):**
   - Em aparelhos Q5 com root, instalar o addon `headless-mem.zip` (`/var/rootdata/installer /path/to/headless-mem.zip`) para elevar `_sys_headless_xlarge` de **30 MiB para 128 MiB**.
   - Após instalar o addon pela primeira vez, encerrar completamente UI e `estagigramd` para que o Navigator QNX aplique o novo `RLIMIT_DATA` na próxima inicialização.

---

## 4. Checklist de Aceitação em Hardware Real (BlackBerry Q5 / BB10 10.3.3)

| ID | Cenário / Procedimento no Q5 | Método de Verificação / Comando QNX | Critério de Aprovação |
| :--- | :--- | :--- | :--- |
| **`TC-Q5-PROC-01`** | Lançamento inicial e verificação de processos ativos | `pidin \| grep -i estagigram` e `slog2info \| grep -i navigator` | `libestagigram.so` e `estagigramd` ativos; zero erro de timeout BPS (< 6 s). |
| **`TC-Q5-PERF-01`** | Medição de *cold start* com cache local ≥ 50 chats | Cronômetro / log de startup entre toque no ícone e render da `ChatListPage` | Tempo total **≤ 3,0 s** (`RNF-01`). |
| **`TC-Q5-MEM-01`** | Consumo de RAM em uso contínuo e chat com mídias | `hogs -n -s 2` e `pidin mem` no terminal do Q5 | UI ≤ 150 MB típico (teto 220 MB); `estagigramd` ≤ 30 MB (perfil restrito) ou ≤ 128 MB com `authman-rlimit` (`RNF-02`). |
| **`TC-Q5-AUTH-01..02`** | Configuração inicial `api_id`/`api_hash` (Caminho B), login por SMS/sessão, senha 2FA e logout | Execução interativa em `LoginPage` (`my.telegram.org` na 1ª abertura -> telefone -> código -> 2FA) e `SettingsPage` | `data/telegram_api.json` salvo em `0600`; sessão autenticada e restaurada ao reabrir app; logout limpa credenciais. |
| **`TC-Q5-CHATLIST-01..02`** | Chats fixados, mudo, pastas e contador de não lidas | Navegação nas abas de pastas e recebimento de mensagem remota | Ordenação correta, badges atualizados e zero truncamento em 720×720. |
| **`TC-Q5-MSG-01..03`** | Formatação, reply, forward, edit, delete e lazy loading | Operações completas em grupo ativo com > 500 mensagens | Rolagem fluida e sincronia exata com cliente Telegram Desktop/Android. |
| **`TC-Q5-MEDIA-01..02`** | Envio/download de foto, documento (`shared`), sticker WebP e web preview | `FilePicker` em `/accounts/1000/shared` e compartilhamento de app externo | Mídias enviadas, recebidas e abertas sem perda de transparência WebP. |
| **`TC-Q5-AV-01`** | Gravação e reprodução de voz OGG/Opus + vídeo H.264 | Gravação no microfone Q5, aproximação ao sensor (earpiece) e play de MP4 (normal e fragmentado) | Áudio inteligível em clientes oficiais; vídeo acelerado por hardware sem distorção de aspecto. |
| **`TC-Q5-SEARCH-01`** | Busca offline (`FTS4`) e busca global `@username` | Modo Avião para busca local + Wi-Fi para busca global | Resultados locais imediatos; canais/usuários públicos encontrados online. |
| **`TC-Q5-HUB-01`** | Notificação LED + conta Hub + **Resposta Rápida direta do Hub** | App fechado, envio de mensagem por outro dispositivo, ação `QUICK_REPLY` e `MARKREAD` | LED pisca; item aparece no Hub; resposta digitada no QWERTY dentro do Hub chega ao destinatário sem abrir o app principal. |
| **`TC-Q5-COVER-01`** | Active Frame minimizado | Minimizar app por gesto swipe-up | Miniatura mostra contagem de não lidas e prévia da última mensagem. |
| **`TC-Q5-STORAGE-01`** | Troca de pasta de download para cartão microSD e limpeza LRU | Configurar `/accounts/1000/removable/sdcard/Estagigram` e testar limpeza manual/automática | Arquivos gravados no microSD; cache respeita cota configurada. |
| **`TC-Q5-NET-01`** | Proxy SOCKS5/MTProto e transição Wi-Fi ↔ 4G/3G | Alternar Wi-Fi durante envio e navegação | Sessão recuperada com backoff exponencial sem precisar reiniciar o app. |
| **`TC-Q5-OFFLINE-01`** | Envio em Modo Avião e entrega ao reconectar | Redigir 3 mensagens offline, fechar UI, reabrir e ligar Wi-Fi | Mensagens persistem na `outbox_queue` e chegam na ordem correta. |
| **`TC-Q5-UI-01`** | Atalhos QWERTY (`T`, `B`, `S`, `R`, `E`, `F`, `N`, `Enter`/`Shift+Enter`) e Temas Claro/Escuro | Navegação completa sem tocar na tela quando aplicável + troca em Ajustes | Nenhum conflito ao digitar texto; tema alterna instantaneamente. |
| **`TC-Q5-BAT-01`** | Monitoramento de bateria em segundo plano (Modo Tempo Real vs. Econômico) | Medição noturna (4–8 h) e `slog2info` | Zero polling curto; drenagem compatível com o perfil escolhido. |

---

## 5. Resultados Obtidos nas Fases 4 e 5 (Build Final ARMv7)

### 5.1 Suíte CTest no Linux Host (`./scripts/build-host.sh`)
- Resultado: **7/7 aprovados (100% tests passed, 0 failed)** em 2,35 s:
  1. `TC_UNIT_JSON_AND_FRAMING`
  2. `TC_UNIT_DATABASE_AND_FTS4`
  3. `TC_UNIT_ENTITIES_AND_RETRY`
  4. `TC_UNIT_CACHE_AND_CODECS`
  5. `TC_UNIT_SHORTCUTS_AND_HUB`
  6. `TC_UNIT_TDLIB_TRANSLATOR`
  7. `TC_INT_ENGINE_IPC_E2E`

### 5.2 Dependências Estáticas e Binários ARMv7 (`ENABLE_TDLIB=ON ./scripts/build-bb10.sh`)
- **Dependências compiladas para QNX `armle-v7` em `build/bb10/prefix/`:**
  - `TDLib v1.8.71` (`libtdjson_static.a`, `libtdjson_private.a`, `libtdclient.a`, `libtdcore.a`, `libtdapi.a`, `libtddb.a`, `libtdsqlite.a`, `libtde2e.a`, `libtdmtproto.a`, `libtdnet.a`, `libtdactor.a`, `libtdutils.a`)
  - `OpenSSL 3.5.7` (`libssl.a`, `libcrypto.a`, com `-fvisibility=hidden`)
  - `libogg 1.3.5` (`libogg.a`), `libopus 1.5.2` (`libopus.a`), `libwebp 1.4.0` (`libwebp.a`, `libsharpyuv.a`)
- **`build/bb10/engine/estagigramd`:** ELF 32-bit LSB executable, ARM, EABI5 (`ldqnx.so.2`), *stripped*, **36 MB** (`36.789.848` bytes; dentro do teto de 45 MB).
  - `readelf -d` (`NEEDED`): exclusivamente bibliotecas nativas do BB10 (`libsqlite3.so.1`, `libz.so.2`, `libsocket.so.3`, `libm.so.2`, `libbps.so.3`, `libc.so.3`), sem dependências externas dinâmicas de SSL/TDLib/codecs/`libc++`.
- **`build/bb10/ui/libestagigram.so`:** ELF 32-bit LSB shared object, ARM, EABI5, *stripped*, **199 KB** (`202.980` bytes), exportando `00008ef8 T main`.

### 5.3 Pacote `.bar` Não Assinado (`./scripts/package-bar.sh`)
- **Arquivo gerado:** `build/bb10/com.estagiarius.estagigram.bar` (**14 MB**, 34 arquivos, `37.090.504` bytes descomprimidos).
- **SHA-256:** `4d54acac41dee18d658ee0cebc86b9b61e93c5b7026a67abf6d0c5f5abc8e2a3`
- **Conteúdo verificado (`unzip -l`):** `META-INF/MANIFEST.MF`, `native/bar-descriptor.xml`, `native/estagigramd`, `native/libestagigram.so`, `native/assets/*.qml`, `native/assets/cards/*.qml`, `native/res_hub/*.png`, ícones `86`/`90`/`96`/`110` e `splash-720x720.png`.

