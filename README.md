# Estagigram (`com.estagiarius.estagigram`)

Cliente nativo de Telegram em **C++ / QML (BlackBerry Cascades)** para **BlackBerry Q5** (BlackBerry OS 10.3.3 com acesso root, arquitetura `armle-v7`, tela 720×720 px e teclado físico QWERTY), desenvolvido segundo o **Modelo em Cascata (*Waterfall*)**.

> **Status Atual:** **Fase 3 (Implementação Modular Sequencial — Gate 3) concluída** na branch `feat/estagigram-v1` com compilação limpa no Linux host (`100%` dos testes unitários e E2E aprovados) e cross-compilação ARMv7 (`libestagigram.so`, `estagigramd` e empacotamento de fumaça `.bar` via `ghcr.io/zsavajji/bb10-cxx20:latest`), aguardando aprovação do **Gate 3** para avançar às **Fases 4 e 5** (compilação completa de TDLib/OpenSSL 3/Opus/WebP ARMv7 e `.bar` final).

## Visão Rápida da Arquitetura

- **UI Cascades (`libestagigram.so`):** Qt 4.8.6 + Cascades 1.4, UI adaptada a 720×720 px, atalhos QWERTY completos, Active Frame (`SceneCover`), reprodução H.264 acelerada por hardware (`mm-renderer`) e **Hub Cards (`card.composer` / `card.previewer`)** para resposta rápida direta pelo BlackBerry Hub.
- **Daemon Headless (`estagigramd`):** C++20 com **TDLib** oficial (MTProto 2.0), OpenSSL 3.x estático isolado, `libopus`/`libogg` para voz, `libwebp` para figurinhas estáticas, SQLite 3 WAL + FTS4, cache LRU, proxy SOCKS5/MTProto e cliente UDS do BlackBerry Hub carregado dinamicamente via `dlopen`.
- **Toolchain de Compilação BB10:** Container Docker comunitário `ghcr.io/zsavajji/bb10-cxx20:latest` (Clang 19, GNU Binutils 2.45, BB10 10.3.1 sysroot, Qt 4.8.6 e `blackberry-nativepackager` para gerar `.bar` não assinado com `-devMode`), além de build CMake nativo no Linux `x86_64` para testes automatizados.

## Compilação Rápida

```bash
# 1. Build e testes automatizados no host Linux x86_64
./scripts/build-host.sh

# 2. Cross-compilacao ARMv7 (libestagigram.so + estagigramd) no Docker BB10
ENABLE_TDLIB=OFF ./scripts/build-bb10.sh

# 3. Empacotamento .bar nao assinado (-devMode)
./scripts/package-bar.sh
```

> Para compilar a versão final com TDLib, OpenSSL 3.x, Opus/Ogg e WebP estáticos para ARMv7 (Fase 5), configure suas credenciais em `config/telegram_api.local.cmake` (a partir de `config/telegram_api.cmake.example`) e execute `./scripts/build-deps-bb10.sh` antes de `ENABLE_TDLIB=ON ./scripts/build-bb10.sh`.

## Documentação do Projeto (Fases 1 e 2)

| Documento | Conteúdo |
| :--- | :--- |
| [Plano Mestre em Cascata](docs/00-plano-cascata.md) | Cronograma de fases, *Stage Gates*, governança e toolchain BB10. |
| [Escopo e Decisões (ADRs)](docs/01-escopo-e-decisoes.md) | Escopo completo v1.0, ADRs 001–007 e registro de riscos QNX/BB10. |
| [Matriz de Rastreabilidade](docs/02-matriz-rastreabilidade.md) | Rastreabilidade completa de `RF-01..RF-16`, `RNF-01..RNF-07` e `RT-4.1..RT-4.4`. |
| [Arquitetura do Sistema](docs/03-arquitetura-sistema.md) | Arquitetura dual-processo, diagramas de sequência, mídia/codecs e manifesto `.bar`. |
| [Contrato IPC e BlackBerry Hub](docs/04-contrato-ipc-e-hub.md) | Protocolo TCP loopback autenticado e integração UDS + Quick Reply Cards no Hub. |
| [Modelo de Dados SQLite](docs/05-modelo-dados-sqlite.sql) | DDL SQLite WAL, busca offline FTS4, fila `outbox_queue`, cache LRU e estado Hub. |
| [Especificação de UI Q5 (720×720)](docs/06-ui-q5-720x720.md) | Wireframes Cascades, Hub Cards, Active Frame e tabela de atalhos QWERTY. |
| [Plano de Verificação e Empacotamento](docs/07-plano-verificacao-e-empacotamento.md) | Suíte automatizada CTest, pipeline `.bar` e checklist de aceite no Q5. |

## Licença

Este projeto é distribuído sob a licença **Mozilla Public License Version 2.0 (MPL-2.0)**. Consulte o arquivo [LICENSE](LICENSE) para mais detalhes.
