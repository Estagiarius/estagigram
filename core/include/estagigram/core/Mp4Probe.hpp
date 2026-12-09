/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_CORE_MP4_PROBE_HPP
#define ESTAGIGRAM_CORE_MP4_PROBE_HPP

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace estagigram {
namespace core {

struct Mp4ProbeResult {
    bool valid;
    bool is_fragmented;
    bool seek_supported;
    int64_t duration_ms;

    Mp4ProbeResult()
        : valid(false)
        , is_fragmented(false)
        , seek_supported(true)
        , duration_ms(0) {}
};

// Header estritamente C++98-compativel para compartilhamento entre core (C++20) e ui (C++98)
class Mp4Probe {
public:
    static Mp4ProbeResult probeBytes(const unsigned char* data, size_t len);
    static Mp4ProbeResult probeFile(const std::string& path);
};

} // namespace core
} // namespace estagigram

#endif
