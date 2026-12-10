/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/BpsNavigatorQnx.hpp"
#include "estagigram/engine/EngineApp.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#ifndef ESTAGIGRAM_API_ID_VALUE
#define ESTAGIGRAM_API_ID_VALUE 0
#endif

#ifndef ESTAGIGRAM_API_HASH_VALUE
#define ESTAGIGRAM_API_HASH_VALUE ""
#endif

#ifndef ESTAGIGRAM_USE_TEST_DC_VALUE
#define ESTAGIGRAM_USE_TEST_DC_VALUE 0
#endif

namespace {
estagigram::engine::EngineApp* g_app = nullptr;

void signalHandler(int) {
    if (g_app) g_app->requestStop();
}

void initRotatedLog(const std::string& data_dir) {
    std::error_code ec;
    std::string log_dir = data_dir + "/logs";
    std::filesystem::create_directories(log_dir, ec);
    std::string log_path = log_dir + "/estagigramd.log";
    std::string prev_path = log_dir + "/estagigramd.log.1";

    if (std::filesystem::exists(log_path, ec) && std::filesystem::file_size(log_path, ec) > 1024U * 1024U) {
        std::filesystem::rename(log_path, prev_path, ec);
    }
    std::freopen(log_path.c_str(), "a", stderr);
    std::setvbuf(stderr, nullptr, _IOLBF, 0);
}
} // namespace

int main(int argc, char** argv) {
    bool child_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && std::string(argv[i]) == "--child") {
            child_mode = true;
        }
    }

    const char* home_env = std::getenv("HOME");
    std::string home = (home_env && *home_env) ? home_env : ".";
    while (home.size() > 1 && home.back() == '/') home.pop_back();
    std::string data_dir;
    if (const char* override_dir = std::getenv("ESTAGIGRAM_DATA_DIR")) {
        data_dir = override_dir;
    } else {
#ifdef __QNXNTO__
        data_dir = home;
#else
        bool ends_with_data = (home.size() >= 5 && home.compare(home.size() - 5, 5, "/data") == 0);
        data_dir = ends_with_data ? home : (home + "/data");
#endif
    }

#ifdef __QNXNTO__
    initRotatedLog(data_dir);
#endif

    // Em modo headless, inicia handshake BPS Navigator (< 6s); em modo --child, a UI gerencia o ciclo de vida.
    estagigram::engine::BpsNavigatorQnx navigator;
    std::unique_ptr<estagigram::engine::ITelegramBackend> tg =
#ifdef ESTAGIGRAM_ENABLE_TDLIB
        estagigram::engine::createTdlibBackend();
#else
        estagigram::engine::createMockTelegramBackend();
#endif

    std::unique_ptr<estagigram::engine::IHubBackend> hub =
#ifdef __QNXNTO__
        estagigram::engine::createQnxHubBackend();
#else
        estagigram::engine::createMockHubBackend();
#endif

    estagigram::engine::EngineApp app(std::move(tg), std::move(hub));
    g_app = &app;

    if (!child_mode) {
        navigator.start(
            [&app]() { app.requestStop(); },
            [&app](const estagigram::engine::InvokeActionEvent& ev) { app.handleInvokeAction(ev); },
            [&app](const std::string& net) { app.handleNetworkChange(net); }
        );
    }

    std::signal(SIGTERM, signalHandler);
    std::signal(SIGINT, signalHandler);

    estagigram::engine::EngineOptions opts;
    opts.data_dir = data_dir;
    opts.asset_dir = "app/native/res_hub";
    opts.api_id = ESTAGIGRAM_API_ID_VALUE;
    opts.api_hash = ESTAGIGRAM_API_HASH_VALUE;
    opts.use_test_dc = (ESTAGIGRAM_USE_TEST_DC_VALUE != 0);
    opts.api_credentials_embedded = (opts.api_id > 0 && !opts.api_hash.empty());

    std::string err;
    if (!app.start(opts, &err)) {
        std::fprintf(stderr, "[estagigramd] startup failed: %s\n", err.c_str());
        if (!child_mode) navigator.stop();
        return 1;
    }

    std::fprintf(stderr, "[estagigramd] listening on 127.0.0.1:%d (child=%d)\n",
                 app.ipcPort(), child_mode ? 1 : 0);
    app.waitUntilStopped();
    app.stop();
    if (!child_mode) navigator.stop();
    g_app = nullptr;
    return 0;
}
