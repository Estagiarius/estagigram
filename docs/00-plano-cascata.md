# Plano Mestre do Projeto em Cascata — Estagigram

## 1. Identificação do Projeto

| Campo | Valor |
| :--- | :--- |
| **Nome do Aplicativo** | Estagigram |
| **Package ID (`.bar`)** | `com.estagiarius.estagigram` |
| **Plataforma Alvo** | BlackBerry Q5 — BlackBerry 10 OS 10.3.3 (QNX Neutrino 6.6, `armle-v7`, acesso root) |
| **Hardware de Referência** | Qualcomm Snapdragon S4 Plus dual-core 1,2 GHz, 2 GB RAM, 8 GB interno + microSD, tela 3,1" 720×720 px (328 ppi), teclado físico QWERTY |
| **Escopo da Versão 1.0** | ERS Completo (`RF-01` a `RF-16`, `RNF-01` a `RNF-07`, `RT-4.1` a `RT-4.4`) |
| **Licença Open-Source** | Mozilla Public License 2.0 ([LICENSE](../LICENSE)) |
| **Branch de Desenvolvimento** | `feat/estagigram-v1` (ramificada de `modelo`) |
| **Metodologia de Engenharia** | Modelo em Cascata (*Waterfall*) com 6 fases sequenciais e *Stage Gates* formais |

---

## 2. Ciclo de Vida em Cascata (*Stage Gates*)

No modelo em cascata adotado pelo Estagigram, nenhuma fase de execução inicia sem que os entregáveis da fase anterior tenham sido revisados e aprovados no respectivo *Stage Gate*. Mudanças após um Gate aprovado exigem análise de impacto formal na Matriz de Rastreabilidade e atualização da linha de base (*baseline*).

```mermaid
flowchart LR
    F1["Fase 1: Analise e Requisitos"] --> G1{"Gate 1: Baseline ERS"}
    G1 --> F2["Fase 2: Arquitetura e Projeto Detalhado"]
    F2 --> G2{"Gate 2: Revisao HLD/LLD e Contratos"}
    G2 --> F3["Fase 3: Implementacao Modular"]
    F3 --> G3{"Gate 3: Codigo Compilado e Integrado"}
    G3 --> F4["Fase 4: Verificacao e Testes"]
    F4 --> G4{"Gate 4: Aprovacao de Qualidade"}
    G4 --> F5["Fase 5: Empacotamento .bar e Implantacao"]
    F5 --> G5{"Gate 5: Aceite no BlackBerry Q5"}
    G5 --> F6["Fase 6: Manutencao e Evolucao"]
```

---

## 3. Detalhamento das Fases

| Fase | Objetivo | Atividades Principais | Entregáveis | Critério de Saída (*Gate*) |
| :--- | :--- | :--- | :--- | :--- |
| **Fase 1 — Análise e Congelamento de Requisitos** | Eliminar ambiguidades da ERS, consolidar decisões técnicas (ADRs) e estabelecer a matriz de rastreabilidade para a v1.0 completa. | Análise dos requisitos `RF-01..RF-16`, `RNF-01..RNF-07` e `RT-4.1..RT-4.4`; avaliação de toolchain BB10; definição de limites de RAM e política de integração com o BlackBerry Hub. | [01-escopo-e-decisoes.md](01-escopo-e-decisoes.md), [02-matriz-rastreabilidade.md](02-matriz-rastreabilidade.md) | **Gate 1 (Aprovado):** Linha de base de requisitos, ADRs e exclusões de escopo congeladas. |
| **Fase 2 — Arquitetura de Software e Projeto Detalhado (HLD/LLD)** | Projetar processos, camadas, modelo de dados SQLite, contrato IPC, integração Hub UDS/Cards, UI 720×720 e plano de verificação antes da codificação. | Desenho dos dois processos (`libestagigram.so` e `estagigramd`), protocolo loopback JSON, DDL SQLite WAL+FTS4, contratos UDS + Quick Reply Cards, wireframes 1:1 e atalhos QWERTY. | [03-arquitetura-sistema.md](03-arquitetura-sistema.md), [04-contrato-ipc-e-hub.md](04-contrato-ipc-e-hub.md), [05-modelo-dados-sqlite.sql](05-modelo-dados-sqlite.sql), [06-ui-q5-720x720.md](06-ui-q5-720x720.md), [07-plano-verificacao-e-empacotamento.md](07-plano-verificacao-e-empacotamento.md) | **Gate 2 (Aprovado):** Revisão e aprovação pelo usuário de toda a arquitetura, contratos e padrões adotados. |
| **Fase 3 — Implementação Modular Sequencial** | Implementar o sistema na ordem rígida de dependências, respeitando a linha de base congelada na Fase 2. | 1) Infraestrutura CMake/Docker/QMake e `bar-descriptor.xml`; 2) Camada `core/` portável (SQLite, outbox, cache LRU, parser de entidades, rede/backoff); 3) Daemon `engine/` (`estagigramd` em C++20 com TDLib, OpenSSL 3.x, Opus/Ogg, WebP e Hub UDS); 4) Interface `ui/` Cascades QML + C++ Qt 4.8 + Hub Cards + Active Frame. | Código-fonte em `core/`, `engine/`, `ui/`, `res_hub/`, `assets/`, `packaging/`, `docker/`, `scripts/` | **Gate 3 (Aprovado):** Compilação limpa no host Linux (`x86_64`) e cross-compilação `armle-v7` no container BB10 sem erros de linkagem ou símbolos. |
| **Fase 4 — Verificação, Validação e Testes** | Comprovar conformidade funcional e não funcional contra a Matriz de Rastreabilidade. | Execução da suíte automatizada CTest no Linux (unidade, integração IPC E2E, `TdlibTranslator` e `Caminho B`); revisão de cobertura `RF-01..RF-16`; preparação do roteiro de campo em hardware real. | Suíte `tests/` aprovada (`7/7`), relatórios de execução e checklist Q5 preenchível ([07-plano-verificacao-e-empacotamento.md](07-plano-verificacao-e-empacotamento.md)) | **Gate 4 (Aprovado):** 100% dos testes automatizados aprovados no host e validação de contrato IPC/UDS concluída. |
| **Fase 5 — Empacotamento (`.bar`) e Implantação** | Gerar o artefato `.bar` não assinado (`-devMode`) e instalar no BlackBerry Q5 com root. | Cross-compile estático ARMv7 (`TDLib v1.8.71`, `OpenSSL 3.5.7`, `libopus 1.5.2`, `libogg 1.3.5`, `libwebp 1.4.0`), linkagem de `estagigramd` e empacotamento via `blackberry-nativepackager -devMode`, pronto para sideload no Q5 e medição em hardware. | `build/bb10/com.estagiarius.estagigram.bar`, checksums SHA-256 e guia de instalação (incluindo addon `authman-rlimit`) | **Gate 5 (Pronto para Teste no Q5):** `.bar` ARMv7 final gerado com TDLib `v1.8.71`; aguardando execução do checklist `TC-Q5-*` no BlackBerry Q5 físico. |
| **Fase 6 — Manutenção e Evolução** | Garantir estabilidade em produção e planejar versões pós-v1.0. | Atualização de versões da TDLib/TL Schema, ajustes de perfil energético e evolução incremental (chamadas VoIP, figurinhas TGS/WebM, recursos futuros). | Releases incrementais (`v1.1+`) e notas de versão | Controle contínuo por ciclo de mudança. |

---

## 4. Governança, Controle de Mudanças e Ecossistema de Build

### 4.1 Política de Controle de Mudanças (*Change Control*)
1. Qualquer alteração em requisitos (`RF-*`, `RNF-*`), esquema SQLite (`docs/05-modelo-dados-sqlite.sql`) ou protocolo IPC (`docs/04-contrato-ipc-e-hub.md`) após a aprovação do **Gate 2** deve ser registrada como adendo de revisão nos documentos de linha de base antes da modificação do código.
2. Credenciais de API do Telegram (`api_id` e `api_hash`) nunca entram no controle de versão; o cliente adota suporte híbrido: no pacote distribuído sem chaves embutidas, o usuário informa suas credenciais uma única vez na primeira tela e o daemon as persiste em `data/telegram_api.json` com permissão `0600` (**Caminho B** padrão), ou o desenvolvedor as injeta localmente no build via `config/telegram_api.local.cmake` / variáveis de ambiente (**Caminho A**), ambas as formas fora do Git.
3. Todo código novo na Fase 3 deve manter compatibilidade com os cabeçalhos de licença **MPL-2.0** e preservar avisos de copyright de bibliotecas de terceiros.

### 4.2 Ecossistema de Compilação Verificado (Cross-Compile BB10)
A restrição inicial pela ausência local do BlackBerry 10 Native SDK foi resolvida pela adoção da toolchain comunitária em Docker para Linux `x86_64`, mantendo separação estrita entre o processo C++20 e o processo Cascades Qt 4.8:

- **Imagem Base de Cross-Compilação:** `ghcr.io/zsavajji/bb10-cxx20:latest` (estende `ghcr.io/xiazy/blackberry10-toolchain` com LLVM `libc++`, `libc++abi` e `libunwind` 19.1.7 para QNX 6.6 `armle-v7`).
- **Artefatos da Toolchain no Container:**
  - Clang 19 + GNU Binutils 2.45 (`arm-unknown-nto-qnx6.5.0eabi`).
  - Sysroot do BlackBerry 10.3.1.995 SDK (`Cascades`, `Qt 4.8.6` `moc`/`rcc`/`uic`, headers `bb/*`, `bps`, `camapi`, `mmrenderer`).
  - Driver `bb10-c++` + `/opt/bb10-toolchain.cmake` para o processo de interface Cascades (`libestagigram.so`, compilado com Dinkumware/Qt 4.8 ABI).
  - Driver `bb10-clang++` + `/opt/bb10-cxx20/share/bb10-cxx20.cmake` para o serviço headless `estagigramd` (`-std=gnu++20` + TDLib + OpenSSL 3.x + codecs).
  - Empacotador oficial `blackberry-nativepackager` para geração do `.bar` não assinado com `-devMode` (dispensando assinatura/debug token em aparelho Q5 com root, considerando que os servidores oficiais de assinatura da BlackBerry foram desativados em janeiro de 2022).
- **Build Nativo no Host (`x86_64`):** CMake padrão do sistema (`g++ 13.3` / `clang++ 18.1`) compila a biblioteca `core/` e toda a suíte de testes unitários e de integração diretamente no Linux para validação contínua sem necessidade de hardware físico.
