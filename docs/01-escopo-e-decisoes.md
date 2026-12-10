# Fase 1 — Escopo, Requisitos Consolidados e Decisões Arquiteturais (ADRs)

## 1. Linha de Base de Escopo (Estagigram v1.0)

Com base na Especificação de Requisitos de Software (ERS) e nas definições aprovadas pelo solicitante, a versão **1.0** do **Estagigram** (`com.estagiarius.estagigram`) cobre integralmente os requisitos funcionais **RF-01 a RF-16**, os requisitos não funcionais **RNF-01 a RNF-07** e os requisitos técnicos da Seção 4 (**RT-4.1 a RT-4.4**), acrescidos da **resposta rápida integrada diretamente ao BlackBerry Hub**.

### 1.1 Resumo Consolidado do Escopo Incluído (v1.0)
- **Autenticação e Sessão (RF-01, RF-02):** Login por telefone, código via SMS ou sessão Telegram ativa, verificação em duas etapas (2FA SRP), logout seguro com limpeza opcional de cache e manutenção de sessão.
- **Lista de Chats e Pastas (RF-03, RF-04, RF-16):** Lista paginada ordenada por última mensagem, chats fixados no topo, contador de não lidas, estado silenciado, prévia da última mensagem, suporte a pastas de chats (*Chat Folders*) e alternância entre tema claro e escuro nativos do Cascades.
- **Mensageria Moderna Completa (RF-05, RF-06, RF-07):** Envio e recebimento em tempo real com aparência e fluxo alinhados aos clientes modernos do Telegram, formatação básica (negrito, itálico, monoespaçado, links clicáveis), responder (*reply*), encaminhar (*forward*), editar, apagar (local ou para todos), indicadores de estado (enviando, enviada, lida) e carregamento sob demanda (*lazy loading*).
- **Mídia, Voz, Vídeo e Figurinhas (RF-08, RF-09, RF-13, RF-14):** Imagens (JPEG/PNG) e documentos via `FilePicker` (`/accounts/1000/shared` e cartão microSD), compartilhamento recebido de outros apps (`bb.action.SHARE`), gravação e reprodução de mensagens de voz (`OGG/Opus` + roteamento earpiece/proximidade), reprodução de vídeo `MP4/H.264` acelerada por hardware (`mm-renderer`), figurinhas estáticas (`WebP`), prévia de links (*web page previews*), seleção de diretório de download (interno/microSD) e gerenciamento manual/automático LRU de cache.
- **Busca e Contatos (RF-10):** Busca local instantânea (`SQLite FTS4`) e busca global na rede Telegram (mensagens, contatos, `@username`, canais públicos).
- **Integração Nativa BlackBerry 10 (RF-11, RF-12):** Notificações com controle de LED do Q5, conta PIM dedicada no **BlackBerry Hub** via UDS, ações rápidas em background (marcar lida/não lida/deletar) e **Cascades Cards de Resposta Rápida / Visualização de Chat / Nova Mensagem diretamente dentro do Hub**, além de **Active Frame (`SceneCover`)** dinâmico.
- **Rede, Confiabilidade e Hardware Q5 (RF-15, RNF-01..RNF-07):** Suporte a proxy MTProto e SOCKS5, alternância transparente Wi-Fi/dados móveis, fila offline (`outbox_queue`), *cold start* ≤ 3 s via leitura direta do banco SQLite local, interface adaptada à tela **720×720 px** e atalhos completos para o **teclado físico QWERTY**.

### 1.2 Exclusões Explícitas (Fora do Escopo v1.0)
- Chamadas de voz e vídeo em tempo real (VoIP / WebRTC / `tgcalls`).
- Visualização ou publicação de *Stories*.
- Execução de *Mini Apps* (WebApps HTML5 complexos e bots interativos WebView).
- Decodificação/renderização de figurinhas animadas em formato `TGS` (Lottie) ou vídeo `WebM`.

---

## 2. Registro de Decisões Arquiteturais (ADRs)

### ADR-001 — Motor Telegram: TDLib em Processo Daemon Separado (`estagigramd`)
- **Contexto:** O SDK oficial do BB10 fornece Qt 4.8 com ABI C++ antiga (Dinkumware `libcpp.so` / GCC 4.6–4.8), incompatível com C++17/20 exigido pela **TDLib** (*Telegram Database Library*), além de enviar OpenSSL 1.0.x obsoleto no sistema. Por outro lado, o usuário solicitou fidelidade máxima aos clientes modernos do Telegram.
- **Decisão:** Adotar a **TDLib `v1.8.71`** compilada em **C++20** (`LLVM libc++` estática) com **OpenSSL `3.5.7`** dentro de um processo *headless* dedicado (`estagigramd`), completamente isolado do processo de interface Cascades (`libestagigram.so`). A comunicação ocorre via socket loopback (`127.0.0.1`) com protocolo JSON e leitura compartilhada do banco SQLite (`WAL`).
- **Alternativas Avaliadas:**
  1. *Implementação MTProto 2.0 própria em C++03/11:* Menor consumo de RAM, porém alto risco de bugs criptográficos, custo proibitivo para cobrir todo o esquema TL moderno (pastas, respostas, edição, prévias, proxies, busca global) e menor fidelidade ao comportamento atual do Telegram.
  2. *TDLib embarcada no processo da UI via wrapper C:* Mistura duas bibliotecas padrão C++ (`libc++` e `libcpp.so`) no mesmo espaço de endereçamento e mata a conexão quando o app é fechado.
- **Consequências:** Fidelidade completa ao protocolo MTProto 2.0 oficial, sincronização confiável, suporte nativo a `Chat Folders`, busca global, proxies e cache de estado, mantendo o app vivo em background para o BlackBerry Hub. Exige tratamento de limites de memória no QNX (`ADR-002`).

### ADR-002 — Orçamento de Memória Flexibilizado e Estratégia `RLIMIT_DATA`
- **Contexto:** Na arquitetura do BlackBerry 10, processos *headless* sem classe de capacidade recebem um teto de `RLIMIT_DATA = 3 MiB` no launcher, e com `_sys_headless_xlarge` recebem **30 MiB** rígidos (`soft == hard`), insuficientes para picos iniciais da TDLib em contas com centenas de chats. O usuário autorizou explicitamente flexibilizar os tetos originais do RNF-02 para priorizar experiência completa.
- **Decisão:**
  1. Declarar `<permission system="true">_sys_headless_xlarge</permission>` no entry point `EstagigramService`.
  2. Configurar a TDLib com perfil enxuto (desativar cache agressivo em RAM, limitar pré-carregamento de mídia, redimensionar miniaturas antes da UI).
  3. Suportar e documentar o addon de root comunitário **`authman-rlimit`** (`128 MiB` para `RLIMIT_DATA` em aparelhos BB10 com root), elevando a margem operacional do `estagigramd` sem instabilidade.
  4. Definir como orçamento atualizado:
     - **UI (`libestagigram.so`):** meta ≤ 150 MB; teto flexível operacional até 220 MB.
     - **Headless (`estagigramd`):** modo compatível ≤ 30 MiB (com limite estrito de cache TDLib) e modo recomendado com `authman-rlimit` ≤ 128 MiB (operação típica entre 35 MB e 70 MB).
- **Consequências:** Elimina encerramentos súbitos (`std::bad_alloc`) na primeira sincronização e permite manter a TDLib residente no Q5 com 2 GB de RAM total.

### ADR-003 — Toolchain em Container Docker BB10 (`bb10-cxx20`) + Build Nativo Host Linux
- **Contexto:** O ambiente Linux `x86_64` atual dispõe de Docker e compiladores modernos, mas não possui o NDK clássico instalado localmente, e a BlackBerry encerrou servidores de assinatura/debug token em 2022.
- **Decisão:**
  1. Utilizar a imagem comunitária **`ghcr.io/zsavajji/bb10-cxx20:latest`** (baseada em `ghcr.io/xiazy/blackberry10-toolchain`) para compilar os dois alvos ARMv7 (`libestagigram.so` via `bb10-c++` + Qt 4.8.6 e `estagigramd` via `bb10-clang++` C++20) e gerar o `.bar` não assinado (`blackberry-nativepackager -devMode`).
  2. Isolar toda a lógica de domínio testável em `core/` e manter uma árvore de build CMake nativa no host Linux (`x86_64`) para rodar testes unitários e de integração continuamente sem depender de dispositivo físico.
- **Consequências:** Compilação reproduzível em qualquer máquina Linux com Docker, zero necessidade de instalar o Momentics IDE legado e empacotamento direto para instalação via *sideload* no Q5 com root.

### ADR-004 — Integração Profunda com BlackBerry Hub (UDS + Cascades Cards de Resposta Rápida)
- **Contexto:** O usuário solicitou integração completa com o BlackBerry Hub e, sendo possível, respostas rápidas diretamente pelo Hub sem exigir troca completa de tela.
- **Decisão:**
  1. Registrar uma conta PIM dedicada (`UDS_ACCOUNT_TYPE_IM`) no daemon `estagigramd` usando a biblioteca do sistema **`libunifieddatasourcec.so` carregada via `dlopen`/`dlsym`** (evitando linkagem direta que arrastaria `QtCore`/`QtGui` Qt4 para dentro do daemon C++20).
  2. Declarar `_sys_access_pim_unified`, `access_pimdomain_messages` e `access_notify_settings_control` no `bar-descriptor.xml`, além de armazenar ícones públicos do Hub em `res_hub/` (evitando o prefixo `assets*`, que conflita com o empacotador).
  3. Registrar ação de contexto na barra de ação do item do Hub (`com.estagiarius.estagigram.QUICK_REPLY` com `UDS_PLACEMENT_BAR`) invocando um **Cascades Card (`card.composer`)** leve sobreposto ao Hub, além de `card.previewer` para leitura/resposta contínua ao tocar no item (`bb.action.OPEN` / `bb.action.VIEW`) e `card.composer` para compor nova mensagem (`bb.action.COMPOSE`).
  4. Ações silenciosas (`MARKREAD`, `MARKUNREAD`, `MARKPRIORREAD`, `DELETE`) roteiam diretamente para o `invoke-target` headless sem abrir janela de UI.
- **Consequências:** Experiência nativa equivalente aos aplicativos oficiais do BB10 (WhatsApp/BBM clássicos): notificações no Hub, LED do Q5, marcar como lida no Hub sincroniza com o Telegram e responder rapidamente direto com o teclado físico QWERTY sem perder o contexto do Hub.

### ADR-005 — Gestão Híbrida de Credenciais API Telegram (`Caminho B` + `Caminho A`) e Segurança Local
- **Contexto:** A API do Telegram exige `api_id` e `api_hash` registrados pelo desenvolvedor, os quais não devem ser expostos em código-fonte público aberto nem distribuídos hardcoded no `.bar` genérico.
- **Decisão:** Adotar o **modelo híbrido (Caminho B padrão + Caminho A opcional)**:
  1. **Caminho B (Padrão no `.bar` distribuído):** Sem credenciais embutidas no binário, `estagigramd` inicia no estado `wait_api_credentials`. Na primeira abertura, a `LoginPage` solicita uma única vez o `api_id` e `api_hash` do usuário (obtidos em `https://my.telegram.org/apps`) via `auth.set_api_credentials` e os grava atomicamente em `data/telegram_api.json` dentro do sandbox com permissão `0600`, seguindo imediatamente para o fluxo normal de telefone → código → 2FA.
  2. **Caminho A (Build local opcional):** Se o desenvolvedor configurar `ESTAGIGRAM_API_ID` / `ESTAGIGRAM_API_HASH` via variáveis de ambiente ou arquivo `config/telegram_api.local.cmake` (ignorado pelo Git), as chaves embutidas têm precedência sobre `telegram_api.json` e a tela inicial pula direto para a entrada do telefone.
  3. **Ambiente e Sandbox:** A flag `ESTAGIGRAM_USE_TEST_DC` permanece disponível para testes no `Test DC`, e dados de sessão da TDLib (`auth_key`), credenciais (`telegram_api.json`) e banco local permanecem restritos ao diretório privado `data/` do sandbox da aplicação.
- **Consequências:** Repositório 100% seguro para publicação open-source; o mesmo `.bar` final pode ser testado por qualquer usuário no Q5 sem recompilação enquanto preserva conveniência para builds locais privados.

### ADR-006 — Licenciamento Open-Source (MPL-2.0)
- **Contexto:** O repositório já contém o arquivo [LICENSE](../LICENSE) com a **Mozilla Public License Version 2.0 (MPL-2.0)** e o usuário pediu para usar uma licença open-source adequada.
- **Decisão:** Manter a **MPL-2.0** para todo o código original do Estagigram. Essa licença copyleft por arquivo é totalmente compatível com as dependências embarcadas:
  - **TDLib:** Boost Software License 1.0 (BSL-1.0)
  - **OpenSSL 3.x:** Apache License 2.0
  - **SQLite 3:** Public Domain
  - **libopus / libogg / libwebp:** BSD-3-Clause
  - **zlib:** zlib License
  - **nlohmann/json:** MIT License
- **Consequências:** Código aberto com proteção contra fechamento de arquivos originais modificados e conformidade legal com todos os componentes empacotados no `.bar`.

### ADR-007 — Política de Energia e Modos do Serviço Headless (Padrão Sugerido)
- **Contexto:** Manter socket persistente no Q5 em segundo plano impacta bateria (estimativa típica de ~2–3%/hora em atividade contínua), enquanto desligar totalmente impede notificações no Hub em tempo real.
- **Decisão (Padrão Proposto para Confirmação no Gate 2):** Adotar como padrão inicial o modo **Tempo Real** (socket TDLib persistente com *keep-alive* adaptativo de rede e *backoff* exponencial em quedas), oferecendo ao usuário em **Configurações → Energia** a troca imediata para:
  - **Econômico:** sincronização em intervalos configuráveis (5, 15 ou 30 min) via `bb.action.system.TIMER_FIRED` com desconexão limpa entre janelas;
  - **Sob Demanda:** serviço ativo apenas enquanto a UI está aberta, encerrando a conexão ao minimizar/fechar.
- **Consequências:** Entrega experiência imediata de mensageiro e Hub desde o primeiro uso, dando controle total de autonomia ao usuário do Q5.

---

## 3. Registro de Riscos Técnicos e Mitigações (Atualizado para BB10 10.3.3 / QNX 6.6)

| ID | Risco | Severidade | Mitigação Definida na Arquitetura |
| :--- | :--- | :--- | :--- |
| **RSK-01** | Navigator QNX encerrar o `estagigramd` por timeout (> 6 s sem handshake BPS) | Crítico | Iniciar thread de eventos **BPS (`bps_initialize` + `navigator_request_events`)** nos primeiros milissegundos de `main()`, antes de abrir SQLite ou TDLib, respondendo também `NAVIGATOR_EXIT` em < 1,5 s para fechamento limpo do WAL. |
| **RSK-02** | Estouro de `RLIMIT_DATA` (30 MiB nativo) durante sincronização inicial da TDLib | Alto | Configurar `use_message_database` enxuto na TDLib, limitar download automático em alta resolução, fornecer perfil de cache restrito e integrar instruções/suporte ao addon root `authman-rlimit` (128 MiB). |
| **RSK-03** | Conflito de símbolos entre OpenSSL 3.x embarcado e OpenSSL 1.0.x do sistema BB10 | Alto | Compilar OpenSSL 3.x estaticamente dentro de `estagigramd` com ocultação de símbolos (`-fvisibility=hidden`) e nunca carregar `libssl.so` do sistema no daemon. |
| **RSK-04** | Ausência de codec Opus nativo no BB10 para mensagens de voz | Alto | Empacotar `libopus` + `libogg` estaticamente em `estagigramd`; converter `.ogg` recebido para WAV temporário reproduzível no `MediaPlayer` e codificar gravações WAV (`AudioRecorder`) para `.ogg/Opus` antes do envio. |
| **RSK-05** | `mm-renderer` do BB10 falhar ou travar seek em vídeos MP4 fragmentados (`moof`/`mvex`) | Médio | Ler duração real dos átomos `mvhd`/`mehd`; se o MP4 for fragmentado ou o `MediaPlayer` recusar `seek`/playback, ocultar barra de seek e acionar botão de abertura no player do sistema (`bb.action.OPEN`). |
| **RSK-06** | Colisão de nomes no `blackberry-nativepackager` para assets do Hub | Médio | Isolar todos os ícones públicos do Hub na pasta `res_hub/` (nunca `assets-*` ou `assets_*`), garantindo declaração `<asset path="res_hub" public="true">res_hub</asset>`. |
| **RSK-07** | Reinício do serviço BlackBerry Hub invalidar o handle UDS | Médio | Implementar reconexão automática em `HubUdsClient` verificando status do serviço e reexecutando `uds_init`/`uds_register_client` e re-sincronização de conta/itens. |
| **RSK-08** | Erro `FLOOD_WAIT_X` ou desconexões frequentes na troca Wi-Fi ↔ Dados Móveis | Médio | Respeitar estritamente o tempo `X` retornado pela TDLib na fila `outbox_queue` e escutar eventos de mudança de rede (`netstatus`/BPS) aplicando `setNetworkType` e *backoff* exponencial com *jitter*. |
| **RSK-09** | `libunifieddatasourcec.so` arrastar bibliotecas Qt4 para o daemon C++20 | Alto | Carregar `libunifieddatasourcec.so` exclusivamente em tempo de execução com `dlopen`/`dlsym` em módulo isolado do `estagigramd`. |
