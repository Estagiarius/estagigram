/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace estagigram::engine {

struct InvokeActionEvent {
    std::string action{};
    std::string mime_type{};
    std::string uri{};
    std::string data{};
};

class BpsNavigatorQnx {
public:
    using ExitCallback = std::function<void()>;
    using InvokeCallback = std::function<void(const InvokeActionEvent& ev)>;
    using NetworkCallback = std::function<void(const std::string& net_type)>; // "wifi" | "cellular" | "offline"

    BpsNavigatorQnx() = default;
    ~BpsNavigatorQnx();

    // No QNX, deve ser chamado nos primeiros ms de main() (timeout de 6s do Navigator)
    bool start(ExitCallback on_exit, InvokeCallback on_invoke, NetworkCallback on_net);
    void stop();

private:
    std::atomic<bool> running_{false};
    std::thread bps_thread_{};
    ExitCallback on_exit_{};
    InvokeCallback on_invoke_{};
    NetworkCallback on_net_{};

    void runLoop();
};

} // namespace estagigram::engine
