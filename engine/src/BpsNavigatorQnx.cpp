/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/engine/BpsNavigatorQnx.hpp"

#ifdef __QNXNTO__
#include <bps/bps.h>
#include <bps/navigator.h>
#include <bps/navigator_invoke.h>
#include <bps/netstatus.h>
#endif

namespace estagigram::engine {

BpsNavigatorQnx::~BpsNavigatorQnx() {
    stop();
}

bool BpsNavigatorQnx::start(ExitCallback on_exit, InvokeCallback on_invoke, NetworkCallback on_net) {
    stop();
    on_exit_ = std::move(on_exit);
    on_invoke_ = std::move(on_invoke);
    on_net_ = std::move(on_net);

#ifdef __QNXNTO__
    if (bps_initialize() != BPS_SUCCESS) {
        return false;
    }
    navigator_request_events(0);
    netstatus_request_events(0);
    running_.store(true);
    bps_thread_ = std::thread(&BpsNavigatorQnx::runLoop, this);
    return true;
#else
    running_.store(true);
    return true;
#endif
}

void BpsNavigatorQnx::stop() {
    bool expected = true;
    if (running_.compare_exchange_strong(expected, false)) {
#ifdef __QNXNTO__
        if (bps_thread_.joinable()) {
            bps_thread_.join();
        }
        bps_shutdown();
#endif
    }
}

void BpsNavigatorQnx::runLoop() {
#ifdef __QNXNTO__
    while (running_.load()) {
        bps_event_t* event = nullptr;
        if (bps_get_event(&event, 200) != BPS_SUCCESS || !event) {
            continue;
        }
        int domain = bps_event_get_domain(event);
        unsigned int code = bps_event_get_code(event);

        if (domain == navigator_get_domain()) {
            if (code == NAVIGATOR_EXIT) {
                running_.store(false);
                if (on_exit_) on_exit_();
                break;
            }
            if (code == NAVIGATOR_INVOKE_TARGET) {
                const navigator_invoke_invocation_t* inv = navigator_invoke_event_get_invocation(event);
                if (inv && on_invoke_) {
                    InvokeActionEvent ev;
                    if (const char* a = navigator_invoke_invocation_get_action(inv)) ev.action = a;
                    if (const char* t = navigator_invoke_invocation_get_type(inv)) ev.mime_type = t;
                    if (const char* u = navigator_invoke_invocation_get_uri(inv)) ev.uri = u;
                    int dlen = navigator_invoke_invocation_get_data_length(inv);
                    const void* dptr = navigator_invoke_invocation_get_data(inv);
                    if (dlen > 0 && dptr) {
                        ev.data.assign(static_cast<const char*>(dptr), static_cast<std::size_t>(dlen));
                    }
                    on_invoke_(ev);
                }
            }
        } else if (domain == netstatus_get_domain() && code == NETSTATUS_INFO) {
            netstatus_info_t* info = netstatus_event_get_info(event);
            if (info && on_net_) {
                bool avail = netstatus_info_get_availability(info);
                if (!avail) {
                    on_net_("offline");
                } else {
                    std::string kind = "wifi";
                    const char* iface = netstatus_info_get_default_interface(info);
                    netstatus_interface_details_t* details = nullptr;
                    if (iface && netstatus_get_interface_details(iface, &details) == BPS_SUCCESS && details) {
                        if (netstatus_interface_get_type(details) == NETSTATUS_INTERFACE_TYPE_CELLULAR) {
                            kind = "cellular";
                        }
                        netstatus_free_interface_details(&details);
                    }
                    on_net_(kind);
                }
            }
        }
    }
#endif
}

} // namespace estagigram::engine
