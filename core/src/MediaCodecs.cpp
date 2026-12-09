/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/MediaCodecs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <zlib.h>

#ifdef ESTAGIGRAM_HAVE_OPUS
#include <ogg/ogg.h>
#include <opus/opus.h>
#endif

#ifdef ESTAGIGRAM_HAVE_WEBP
#include <webp/decode.h>
#endif

namespace estagigram::core {
namespace {

void writeLe16(unsigned char* p, std::uint16_t v) {
    p[0] = static_cast<unsigned char>(v & 0xFF);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
}

void writeLe32(unsigned char* p, std::uint32_t v) {
    p[0] = static_cast<unsigned char>(v & 0xFF);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    p[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
    p[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
}

void writeBe32(unsigned char* p, std::uint32_t v) {
    p[0] = static_cast<unsigned char>((v >> 24) & 0xFF);
    p[1] = static_cast<unsigned char>((v >> 16) & 0xFF);
    p[2] = static_cast<unsigned char>((v >> 8) & 0xFF);
    p[3] = static_cast<unsigned char>(v & 0xFF);
}

std::uint16_t readLe16(const unsigned char* p) {
    return static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t readLe32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t readLe64(const unsigned char* p) {
    return static_cast<std::uint64_t>(readLe32(p)) |
           (static_cast<std::uint64_t>(readLe32(p + 4)) << 32);
}

bool readEntireFile(const std::string& path, std::vector<unsigned char>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    unsigned char buf[16384];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.insert(out.end(), buf, buf + n);
        if (out.size() > 64U * 1024U * 1024U) {
            std::fclose(f);
            return false;
        }
    }
    std::fclose(f);
    return !out.empty();
}

} // namespace

bool OpusCodec::writeWavFile(const std::string& path, const WavData& wav) {
    if (wav.channels <= 0 || wav.channels > 2 || wav.sample_rate <= 0) return false;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    std::uint32_t data_bytes = static_cast<std::uint32_t>(wav.samples.size() * sizeof(std::int16_t));
    std::uint32_t riff_size = 36 + data_bytes;
    unsigned char hdr[44];
    std::memcpy(hdr, "RIFF", 4);
    writeLe32(hdr + 4, riff_size);
    std::memcpy(hdr + 8, "WAVE", 4);
    std::memcpy(hdr + 12, "fmt ", 4);
    writeLe32(hdr + 16, 16);
    writeLe16(hdr + 20, 1); // PCM
    writeLe16(hdr + 22, static_cast<std::uint16_t>(wav.channels));
    writeLe32(hdr + 24, static_cast<std::uint32_t>(wav.sample_rate));
    writeLe32(hdr + 28, static_cast<std::uint32_t>(wav.sample_rate * wav.channels * 2));
    writeLe16(hdr + 32, static_cast<std::uint16_t>(wav.channels * 2));
    writeLe16(hdr + 34, 16);
    std::memcpy(hdr + 36, "data", 4);
    writeLe32(hdr + 40, data_bytes);

    bool ok = (std::fwrite(hdr, 1, 44, f) == 44);
    if (ok && data_bytes > 0) {
        ok = (std::fwrite(wav.samples.data(), 1, data_bytes, f) == data_bytes);
    }
    std::fclose(f);
    return ok;
}

bool OpusCodec::readWavFile(const std::string& path, WavData& out_wav) {
    std::vector<unsigned char> raw;
    if (!readEntireFile(path, raw) || raw.size() < 44) return false;
    if (std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0) return false;

    std::size_t pos = 12;
    bool got_fmt = false;
    bool got_data = false;
    std::uint16_t audio_fmt = 0;
    std::uint16_t bits = 0;

    while (pos + 8 <= raw.size()) {
        const unsigned char* id = raw.data() + pos;
        std::uint32_t sz = readLe32(raw.data() + pos + 4);
        pos += 8;
        if (pos + sz > raw.size()) break;
        if (std::memcmp(id, "fmt ", 4) == 0 && sz >= 16) {
            audio_fmt = readLe16(raw.data() + pos);
            out_wav.channels = static_cast<int>(readLe16(raw.data() + pos + 2));
            out_wav.sample_rate = static_cast<int>(readLe32(raw.data() + pos + 4));
            bits = readLe16(raw.data() + pos + 14);
            got_fmt = true;
        } else if (std::memcmp(id, "data", 4) == 0 && got_fmt) {
            if (audio_fmt != 1 || bits != 16 || out_wav.channels <= 0 || out_wav.channels > 2) return false;
            std::size_t count = sz / 2;
            out_wav.samples.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                out_wav.samples[i] = static_cast<std::int16_t>(readLe16(raw.data() + pos + i * 2));
            }
            got_data = true;
            break;
        }
        pos += sz + (sz & 1U);
    }
    return got_fmt && got_data;
}

std::vector<int> OpusCodec::computeWaveform(const std::vector<std::int16_t>& samples, int bars) {
    std::vector<int> wf(static_cast<std::size_t>(std::max(1, bars)), 0);
    if (samples.empty() || bars <= 0) return wf;
    std::size_t step = std::max<std::size_t>(1, samples.size() / static_cast<std::size_t>(bars));
    for (int b = 0; b < bars; ++b) {
        std::size_t begin = static_cast<std::size_t>(b) * step;
        if (begin >= samples.size()) break;
        std::size_t end = std::min(samples.size(), begin + step);
        std::int32_t peak = 0;
        for (std::size_t i = begin; i < end; ++i) {
            std::int32_t v = std::abs(static_cast<int>(samples[i]));
            if (v > peak) peak = v;
        }
        wf[static_cast<std::size_t>(b)] = std::min(31, static_cast<int>((peak * 31) / 32767));
    }
    return wf;
}

bool OpusCodec::encodePcmToOggOpus(const WavData& wav, const std::string& ogg_path, int bitrate) {
#ifdef ESTAGIGRAM_HAVE_OPUS
    if (wav.sample_rate != 48000 || (wav.channels != 1 && wav.channels != 2)) return false;
    int err = 0;
    OpusEncoder* enc = opus_encoder_create(wav.sample_rate, wav.channels, OPUS_APPLICATION_VOIP, &err);
    if (!enc || err != OPUS_OK) {
        if (enc) opus_encoder_destroy(enc);
        return false;
    }
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(bitrate));

    ogg_stream_state os;
    if (ogg_stream_init(&os, 0x45535447) != 0) {
        opus_encoder_destroy(enc);
        return false;
    }

    FILE* fout = std::fopen(ogg_path.c_str(), "wb");
    if (!fout) {
        ogg_stream_clear(&os);
        opus_encoder_destroy(enc);
        return false;
    }

    auto flushPages = [&](bool force) {
        ogg_page og;
        while (force ? (ogg_stream_flush(&os, &og) != 0) : (ogg_stream_pageout(&os, &og) != 0)) {
            std::fwrite(og.header, 1, static_cast<std::size_t>(og.header_len), fout);
            std::fwrite(og.body, 1, static_cast<std::size_t>(og.body_len), fout);
        }
    };

    // OpusHead (RFC 7845)
    unsigned char opus_head[19];
    std::memcpy(opus_head, "OpusHead", 8);
    opus_head[8] = 1;
    opus_head[9] = static_cast<unsigned char>(wav.channels);
    writeLe16(opus_head + 10, 312); // pre-skip padrao
    writeLe32(opus_head + 12, static_cast<std::uint32_t>(wav.sample_rate));
    writeLe16(opus_head + 16, 0);
    opus_head[18] = 0;

    ogg_packet p_head {};
    p_head.packet = opus_head;
    p_head.bytes = sizeof(opus_head);
    p_head.b_o_s = 1;
    p_head.e_o_s = 0;
    p_head.granulepos = 0;
    p_head.packetno = 0;
    ogg_stream_packetin(&os, &p_head);
    flushPages(true);

    // OpusTags
    const char vendor[] = "Estagigram";
    unsigned char tags[32];
    std::memcpy(tags, "OpusTags", 8);
    writeLe32(tags + 8, static_cast<std::uint32_t>(sizeof(vendor) - 1));
    std::memcpy(tags + 12, vendor, sizeof(vendor) - 1);
    writeLe32(tags + 12 + (sizeof(vendor) - 1), 0);

    ogg_packet p_tags {};
    p_tags.packet = tags;
    p_tags.bytes = 16 + static_cast<long>(sizeof(vendor) - 1);
    p_tags.b_o_s = 0;
    p_tags.e_o_s = 0;
    p_tags.granulepos = 0;
    p_tags.packetno = 1;
    ogg_stream_packetin(&os, &p_tags);
    flushPages(true);

    const int frame_size = 960; // 20 ms a 48 kHz
    const std::size_t frame_samples = static_cast<std::size_t>(frame_size * wav.channels);
    std::vector<std::int16_t> pcm(frame_samples, 0);
    unsigned char packet_buf[4000];
    std::int64_t granule = 0;
    std::int64_t packetno = 2;

    std::size_t total = wav.samples.size();
    std::size_t offset = 0;
    if (total == 0) total = frame_samples;

    while (offset < total) {
        std::fill(pcm.begin(), pcm.end(), 0);
        std::size_t avail = (offset < wav.samples.size()) ? std::min(frame_samples, wav.samples.size() - offset) : 0;
        if (avail > 0) {
            std::memcpy(pcm.data(), wav.samples.data() + offset, avail * sizeof(std::int16_t));
        }
        int nbytes = opus_encode(enc, pcm.data(), frame_size, packet_buf, sizeof(packet_buf));
        if (nbytes < 0) {
            std::fclose(fout);
            ogg_stream_clear(&os);
            opus_encoder_destroy(enc);
            return false;
        }
        offset += frame_samples;
        granule += frame_size;

        ogg_packet op {};
        op.packet = packet_buf;
        op.bytes = nbytes;
        op.b_o_s = 0;
        op.e_o_s = (offset >= total) ? 1 : 0;
        op.granulepos = granule;
        op.packetno = packetno++;
        ogg_stream_packetin(&os, &op);
        flushPages(op.e_o_s != 0);
    }

    std::fclose(fout);
    ogg_stream_clear(&os);
    opus_encoder_destroy(enc);
    return true;
#else
    (void)wav;
    (void)ogg_path;
    (void)bitrate;
    return false;
#endif
}

bool OpusCodec::decodeOggOpusToWav(const std::string& ogg_path, const std::string& wav_path) {
#ifdef ESTAGIGRAM_HAVE_OPUS
    std::vector<unsigned char> raw;
    if (!readEntireFile(ogg_path, raw)) return false;

    ogg_sync_state oy;
    ogg_sync_init(&oy);
    char* dst = ogg_sync_buffer(&oy, static_cast<long>(raw.size()));
    std::memcpy(dst, raw.data(), raw.size());
    ogg_sync_wrote(&oy, static_cast<long>(raw.size()));

    ogg_page og;
    ogg_stream_state os;
    bool stream_init = false;
    bool got_head = false;
    bool got_tags = false;
    int channels = 1;
    std::uint16_t pre_skip = 0;
    OpusDecoder* dec = nullptr;
    WavData wav;
    wav.sample_rate = 48000;

    std::vector<std::int16_t> frame_buf(5760 * 2);

    while (ogg_sync_pageout(&oy, &og) == 1) {
        if (!stream_init) {
            ogg_stream_init(&os, ogg_page_serialno(&og));
            stream_init = true;
        }
        ogg_stream_pagein(&os, &og);
        ogg_packet op;
        while (ogg_stream_packetout(&os, &op) == 1) {
            if (!got_head) {
                if (op.bytes < 19 || std::memcmp(op.packet, "OpusHead", 8) != 0) {
                    if (dec) opus_decoder_destroy(dec);
                    ogg_stream_clear(&os);
                    ogg_sync_clear(&oy);
                    return false;
                }
                channels = std::clamp<int>(op.packet[9], 1, 2);
                pre_skip = readLe16(op.packet + 10);
                wav.channels = channels;
                int err = 0;
                dec = opus_decoder_create(48000, channels, &err);
                if (!dec || err != OPUS_OK) {
                    if (dec) opus_decoder_destroy(dec);
                    ogg_stream_clear(&os);
                    ogg_sync_clear(&oy);
                    return false;
                }
                got_head = true;
            } else if (!got_tags) {
                got_tags = true;
            } else {
                int ns = opus_decode(dec, op.packet, static_cast<opus_int32>(op.bytes), frame_buf.data(), 5760, 0);
                if (ns > 0) {
                    std::size_t total = static_cast<std::size_t>(ns * channels);
                    wav.samples.insert(wav.samples.end(), frame_buf.begin(), frame_buf.begin() + static_cast<std::ptrdiff_t>(total));
                }
            }
        }
    }

    if (pre_skip > 0) {
        std::size_t skip_samples = static_cast<std::size_t>(pre_skip) * static_cast<std::size_t>(channels);
        if (skip_samples < wav.samples.size()) {
            wav.samples.erase(wav.samples.begin(), wav.samples.begin() + static_cast<std::ptrdiff_t>(skip_samples));
        }
    }

    if (dec) opus_decoder_destroy(dec);
    if (stream_init) ogg_stream_clear(&os);
    ogg_sync_clear(&oy);
    return got_head && writeWavFile(wav_path, wav);
#else
    (void)ogg_path;
    (void)wav_path;
    return false;
#endif
}

bool WebpCodec::decodeFileToRgba(const std::string& webp_path, RgbaImage& out_img) {
#ifdef ESTAGIGRAM_HAVE_WEBP
    std::vector<unsigned char> raw;
    if (!readEntireFile(webp_path, raw)) return false;
    int w = 0, h = 0;
    uint8_t* decoded = WebPDecodeRGBA(raw.data(), raw.size(), &w, &h);
    if (!decoded || w <= 0 || h <= 0) {
        if (decoded) WebPFree(decoded);
        return false;
    }
    out_img.width = w;
    out_img.height = h;
    out_img.pixels.assign(decoded, decoded + static_cast<std::size_t>(w * h * 4));
    WebPFree(decoded);
    return true;
#else
    (void)webp_path;
    (void)out_img;
    return false;
#endif
}

bool WebpCodec::writeRgbaAsPng(const RgbaImage& img, const std::string& png_path) {
    if (img.width <= 0 || img.height <= 0) return false;
    std::size_t expected = static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4U;
    if (img.pixels.size() != expected) return false;

    std::size_t stride = static_cast<std::size_t>(img.width) * 4U;
    std::vector<unsigned char> scanlines;
    scanlines.reserve(static_cast<std::size_t>(img.height) * (1U + stride));
    for (int y = 0; y < img.height; ++y) {
        scanlines.push_back(0); // filter type 0
        const unsigned char* row = img.pixels.data() + static_cast<std::size_t>(y) * stride;
        scanlines.insert(scanlines.end(), row, row + stride);
    }

    uLongf comp_bound = compressBound(static_cast<uLong>(scanlines.size()));
    std::vector<unsigned char> idat(comp_bound);
    uLongf comp_len = comp_bound;
    if (compress2(idat.data(), &comp_len, scanlines.data(), static_cast<uLong>(scanlines.size()), Z_BEST_SPEED) != Z_OK) {
        return false;
    }
    idat.resize(comp_len);

    FILE* f = std::fopen(png_path.c_str(), "wb");
    if (!f) return false;

    static const unsigned char kSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::fwrite(kSig, 1, 8, f);

    auto writeChunk = [&](const char tag[4], const unsigned char* data, std::uint32_t len) {
        unsigned char len_be[4];
        writeBe32(len_be, len);
        std::fwrite(len_be, 1, 4, f);
        std::fwrite(tag, 1, 4, f);
        if (len > 0) std::fwrite(data, 1, len, f);
        uLong crc = crc32(0L, Z_NULL, 0);
        crc = crc32(crc, reinterpret_cast<const Bytef*>(tag), 4);
        if (len > 0) crc = crc32(crc, data, len);
        unsigned char crc_be[4];
        writeBe32(crc_be, static_cast<std::uint32_t>(crc));
        std::fwrite(crc_be, 1, 4, f);
    };

    unsigned char ihdr[13];
    writeBe32(ihdr, static_cast<std::uint32_t>(img.width));
    writeBe32(ihdr + 4, static_cast<std::uint32_t>(img.height));
    ihdr[8] = 8; // bit depth
    ihdr[9] = 6; // RGBA
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    writeChunk("IHDR", ihdr, 13);
    writeChunk("IDAT", idat.data(), static_cast<std::uint32_t>(idat.size()));
    writeChunk("IEND", nullptr, 0);

    std::fclose(f);
    return true;
}

bool WebpCodec::convertWebpToPng(const std::string& webp_path, const std::string& png_path) {
    RgbaImage img;
    if (!decodeFileToRgba(webp_path, img)) return false;
    return writeRgbaAsPng(img, png_path);
}

RgbaImage ThumbScaler::scaleToFit(const RgbaImage& src, int max_dim) {
    if (src.width <= 0 || src.height <= 0 || max_dim <= 0) return {};
    if (src.width <= max_dim && src.height <= max_dim) return src;

    double scale = static_cast<double>(max_dim) / static_cast<double>(std::max(src.width, src.height));
    int nw = std::max(1, static_cast<int>(std::lround(src.width * scale)));
    int nh = std::max(1, static_cast<int>(std::lround(src.height * scale)));

    RgbaImage dst;
    dst.width = nw;
    dst.height = nh;
    dst.pixels.resize(static_cast<std::size_t>(nw * nh * 4));

    for (int y = 0; y < nh; ++y) {
        int sy = std::min(src.height - 1, (y * src.height) / nh);
        for (int x = 0; x < nw; ++x) {
            int sx = std::min(src.width - 1, (x * src.width) / nw);
            const unsigned char* sp = src.pixels.data() + static_cast<std::size_t>((sy * src.width + sx) * 4);
            unsigned char* dp = dst.pixels.data() + static_cast<std::size_t>((y * nw + x) * 4);
            std::memcpy(dp, sp, 4);
        }
    }
    return dst;
}

} // namespace estagigram::core
