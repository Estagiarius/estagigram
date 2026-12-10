# Estagigram (`com.estagiarius.estagigram`)

Cliente nativo de Telegram em **C++ / QML (BlackBerry Cascades)** para **BlackBerry Q5** (BlackBerry OS 10.3.3 com acesso root, arquitetura `armle-v7`, tela 720×720 px e teclado físico QWERTY), desenvolvido segundo o **Modelo em Cascata (*Waterfall*)**.

> **Status Atual:** **Fases 4 e 5 concluídas (pronto para teste e aceite Gate 5 no BlackBerry Q5)** na branch `feat/estagigram-v1`. A suíte automatizada no Linux host (`7/7` CTest) foi aprovada e o pacote `.bar` ARMv7 final (`build/bb10/com.estagiarius.estagigram.bar`) foi gerado com **TDLib `v1.8.71`**, **OpenSSL `3.5.7`**, **`libopus 1.5.2`**, **`libogg 1.3.5`** e **`libwebp 1.4.0`** linkados estaticamente em `estagigramd`.

## Visão Rápida da Arquitetura

- **UI Cascades (`libestagigram.so`):** Qt 4.8.6 + Cascades 1.4, UI adaptada a 720×720 px, atalhos QWERTY completos, Active Frame (`SceneCover`), reprodução H.264 acelerada por hardware (`mm-renderer`) e **Hub Cards (`card.composer` / `card.previewer`)** para resposta rápida direta pelo BlackBerry Hub.
- **Daemon Headless (`estagigramd`):** C++20 com **TDLib `v1.8.71`** (MTProto 2.0), OpenSSL `3.5.7` estático isolado, `libopus`/`libogg` para voz, `libwebp` para figurinhas estáticas, SQLite 3 WAL + FTS4, cache LRU, proxy SOCKS5/MTProto e cliente UDS do BlackBerry Hub carregado dinamicamente via `dlopen`.
- **Toolchain de Compilação BB10:** Container Docker comunitário `ghcr.io/zsavajji/bb10-cxx20:latest` (Clang 19, GNU Binutils 2.45, BB10 10.3.1 sysroot, Qt 4.8.6 e `blackberry-nativepackager` para gerar `.bar` não assinado com `-devMode`), além de build CMake nativo no Linux `x86_64` para testes automatizados.

## Compilação Rápida

```bash
# 1. Build e testes automatizados no host Linux x86_64 (7/7 CTest)
./scripts/build-host.sh

# 2. Cross-compilacao das dependencias estaticas ARMv7 (OpenSSL 3.5.7, Opus/Ogg, WebP, TDLib v1.8.71)
JOBS=2 ./scripts/build-deps-bb10.sh

# 3. Cross-compilacao ARMv7 (estagigramd com TDLib + libestagigram.so) no Docker BB10
ENABLE_TDLIB=ON ./scripts/build-bb10.sh

# 4. Empacotamento .bar nao assinado (-devMode) + SHA-256
./scripts/package-bar.sh
```

> Para compilar sem dependências pesadas apenas para checagem rápida da interface/IPC, utilize `ENABLE_TDLIB=OFF ./scripts/build-bb10.sh`.

## Instalação (*Sideload*) e Primeiro Uso no BlackBerry Q5

1. **Instalar o pacote `.bar`:**
   - Utilize `build/bb10/com.estagiarius.estagigram.bar` via **Sachesi**, **Darcy's BB Tools**, **bbinstaller**, **DDPB** ou **`blackberry-deploy`** (com o Modo de Desenvolvedor ativo no Q5 ou via acesso root).
2. **Recomendação de RAM (`authman-rlimit`):**
   - Em aparelhos BB10 com acesso root, recomenda-se instalar o addon `authman-rlimit` (`headless-mem.zip`) para ampliar `_sys_headless_xlarge` de `30 MiB` para `128 MiB`, evitando `std::bad_alloc` durante sincronizações grandes na TDLib. Após instalar o addon pela primeira vez, encerre completamente UI e daemon antes de reabrir o app.
3. **Configuração inicial de API no aparelho (Caminho B — padrão no `.bar` distribuído):**
   - Por segurança, o código-fonte público e o `.bar` padrão **não** embutem `api_id` nem `api_hash` do desenvolvedor.
   - Na primeira abertura no Q5, a tela inicial (`LoginPage`) solicita uma única vez seu **`api_id`** (numérico) e **`api_hash`** (hexadecimal), obtidos gratuitamente em `https://my.telegram.org/apps` (*API development tools*).
   - As credenciais informadas ficam salvas localmente apenas no sandbox privado do app (`data/telegram_api.json`, permissão `0600`). Em seguida, prossiga com o **login normal da sua conta Telegram**: número de telefone → código recebido por SMS/Telegram ativo → senha 2FA (se configurada na conta).
4. **Build local com chaves embutidas (Caminho A — opcional):**
   - Desenvolvedores que preferirem embutir suas próprias chaves em tempo de compilação local podem copiar `config/telegram_api.cmake.example` para `config/telegram_api.local.cmake` (ignorado pelo Git) antes de rodar `ENABLE_TDLIB=ON ./scripts/build-bb10.sh`. Chaves embutidas têm precedência e pulam a etapa inicial de configuração no Q5.

## Documentação do Projeto (Modelo em Cascata)

| Documento | Conteúdo |
| :--- | :--- |
| [Plano Mestre em Cascata](docs/00-plano-cascata.md) | Cronograma de fases, *Stage Gates*, governança e toolchain BB10. |
| [Escopo e Decisões (ADRs)](docs/01-escopo-e-decisoes.md) | Escopo completo v1.0, ADRs 001–007 e registro de riscos QNX/BB10. |
| [Matriz de Rastreabilidade](docs/02-matriz-rastreabilidade.md) | Rastreabilidade completa de `RF-01..RF-16`, `RNF-01..RNF-07` e `RT-4.1..RT-4.4`. |
| [Arquitetura do Sistema](docs/03-arquitetura-sistema.md) | Arquitetura dual-processo, diagramas de sequência, mídia/codecs e manifesto `.bar`. |
| [Contrato IPC e BlackBerry Hub](docs/04-contrato-ipc-e-hub.md) | Protocolo TCP loopback autenticado e integração UDS + Quick Reply Cards no Hub. |
| [Modelo de Dados SQLite](docs/05-modelo-dados-sqlite.sql) | DDL SQLite WAL, busca offline FTS4, fila `outbox_queue`, cache LRU e estado Hub. |
| [Especificação de UI Q5 (720×720)](docs/06-ui-q5-720x720.md) | Wireframes Cascades, Hub Cards, Active Frame e tabela de atalhos QWERTY. |
| [Plano de Verificação e Empacotamento](docs/07-plano-verificacao-e-empacotamento.md) | Suíte automatizada CTest (`7/7`), build `.bar` ARMv7 e checklist de aceite no Q5. |

## Licença

Este projeto é distribuído sob a licença **Mozilla Public License Version 2.0 (MPL-2.0)**. Consulte o arquivo [LICENSE](LICENSE) para mais detalhes.
