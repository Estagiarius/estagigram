/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/Mp4Probe.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace estagigram {
namespace core {
namespace {

uint32_t readU32BE(const unsigned char* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint64_t readU64BE(const unsigned char* p) {
    return (static_cast<uint64_t>(readU32BE(p)) << 32) | static_cast<uint64_t>(readU32BE(p + 4));
}

bool tagIs(const unsigned char* p, const char* fourcc) {
    return std::memcmp(p, fourcc, 4) == 0;
}

void scanBoxes(const unsigned char* data, size_t start, size_t end, Mp4ProbeResult& res) {
    size_t pos = start;
    while (pos + 8 <= end) {
        uint64_t box_size = readU32BE(data + pos);
        size_t hdr_len = 8;
        if (box_size == 1) {
            if (pos + 16 > end) break;
            box_size = readU64BE(data + pos + 8);
            hdr_len = 16;
        } else if (box_size == 0) {
            box_size = end - pos;
        }
        if (box_size < hdr_len || pos + box_size > end) break;

        const unsigned char* tag = data + pos + 4;
        size_t payload_off = pos + hdr_len;
        size_t payload_end = pos + static_cast<size_t>(box_size);

        if (tagIs(tag, "ftyp") || tagIs(tag, "moov")) {
            res.valid = true;
        }
        if (tagIs(tag, "moof")) {
            res.is_fragmented = true;
            res.seek_supported = false;
        } else if (tagIs(tag, "moov") || tagIs(tag, "mvex")) {
            scanBoxes(data, payload_off, payload_end, res);
        } else if (tagIs(tag, "mvhd")) {
            res.valid = true;
            if (payload_off + 20 <= payload_end) {
                unsigned char version = data[payload_off];
                uint32_t timescale = 0;
                uint64_t duration = 0;
                if (version == 0 && payload_off + 20 <= payload_end) {
                    timescale = readU32BE(data + payload_off + 12);
                    duration = readU32BE(data + payload_off + 16);
                } else if (version == 1 && payload_off + 32 <= payload_end) {
                    timescale = readU32BE(data + payload_off + 20);
                    duration = readU64BE(data + payload_off + 24);
                }
                if (timescale > 0 && duration > 0 && res.duration_ms == 0) {
                    res.duration_ms = static_cast<int64_t>((duration * 1000ULL) / timescale);
                }
            }
        } else if (tagIs(tag, "mehd")) {
            res.is_fragmented = true;
            res.seek_supported = false;
            if (payload_off + 8 <= payload_end) {
                unsigned char version = data[payload_off];
                uint64_t frag_dur = 0;
                if (version == 0) {
                    frag_dur = readU32BE(data + payload_off + 4);
                } else if (version == 1 && payload_off + 12 <= payload_end) {
                    frag_dur = readU64BE(data + payload_off + 4);
                }
                if (frag_dur > 0 && res.duration_ms == 0) {
                    // mehd usa timescale do movie header (fallback 1000 ms)
                    res.duration_ms = static_cast<int64_t>(frag_dur);
                }
            }
        }
        pos = payload_end;
    }
}

} // namespace

Mp4ProbeResult Mp4Probe::probeBytes(const unsigned char* data, size_t len) {
    Mp4ProbeResult res;
    if (!data || len < 8) return res;
    scanBoxes(data, 0, len, res);
    if (res.is_fragmented) {
        res.seek_supported = false;
    }
    return res;
}

Mp4ProbeResult Mp4Probe::probeFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return Mp4ProbeResult();
    // Limita leitura inicial a 4 MiB para cabecalhos MP4 sem carregar videos inteiros na RAM
    const size_t kMaxRead = 4U * 1024U * 1024U;
    std::vector<unsigned char> buf(65536);
    std::vector<unsigned char> all;
    size_t n = 0;
    while (all.size() < kMaxRead && (n = std::fread(&buf[0], 1, buf.size(), f)) > 0) {
        size_t take = (all.size() + n > kMaxRead) ? (kMaxRead - all.size()) : n;
        all.insert(all.end(), buf.begin(), buf.begin() + static_cast<ptrdiff_t>(take));
    }
    std::fclose(f);
    if (all.empty()) return Mp4ProbeResult();
    return probeBytes(&all[0], all.size());
}

} // namespace core
} // namespace estagigram
