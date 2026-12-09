# Estagigram (`com.estagiarius.estagigram`)

Cliente nativo de Telegram em **C++ / QML (BlackBerry Cascades)** para **BlackBerry Q5** (BlackBerry OS 10.3.3 com acesso root, arquitetura `armle-v7`, tela 720×720 px e teclado físico QWERTY), desenvolvido segundo o **Modelo em Cascata (*Waterfall*)**.

> **Status Atual:** Fases 1 e 2 (Análise de Requisitos, Decisões Arquiteturais e Projeto Detalhado HLD/LLD) concluídas na branch `feat/estagigram-v1`, aguardando revisão e aprovação do **Gate 2** antes do início da Fase 3 (Implementação).

## Visão Rápida da Arquitetura

- **UI Cascades (`libestagigram.so`):** Qt 4.8.6 + Cascades 1.4, UI adaptada a 720×720 px, atalhos QWERTY completos, Active Frame (`SceneCover`), reprodução H.264 acelerada por hardware (`mm-renderer`) e **Hub Cards (`card.composer` / `card.previewer`)** para resposta rápida direta pelo BlackBerry Hub.
- **Daemon Headless (`estagigramd`):** C++20 com **TDLib** oficial (MTProto 2.0), OpenSSL 3.x estático isolado, `libopus`/`libogg` para voz, `libwebp` para figurinhas estáticas, SQLite 3 WAL + FTS4, cache LRU, proxy SOCKS5/MTProto e cliente UDS do BlackBerry Hub carregado dinamicamente via `dlopen`.
- **Toolchain de Compilação BB10:** Container Docker comunitário `ghcr.io/zsavajji/bb10-cxx20:latest` (Clang 19, GNU Binutils 2.45, BB10 10.3.1 sysroot, Qt 4.8.6 e `blackberry-nativepackager` para gerar `.bar` não assinado com `-devMode`), além de build CMake nativo no Linux `x86_64` para testes automatizados.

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
