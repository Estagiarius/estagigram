#include "estagigram/core/CacheManager.hpp"
#include "estagigram/core/Database.hpp"
#include "estagigram/core/MediaCodecs.hpp"
#include "estagigram/core/Mp4Probe.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

#ifdef ESTAGIGRAM_HAVE_WEBP
#include <webp/encode.h>
#endif

using namespace estagigram::core;

namespace {
void pushBe32(std::vector<unsigned char>& v, uint32_t x) {
    v.push_back(static_cast<unsigned char>((x >> 24) & 0xFF));
    v.push_back(static_cast<unsigned char>((x >> 16) & 0xFF));
    v.push_back(static_cast<unsigned char>((x >> 8) & 0xFF));
    v.push_back(static_cast<unsigned char>(x & 0xFF));
}

void pushBox(std::vector<unsigned char>& dst, const char tag[4], const std::vector<unsigned char>& payload) {
    pushBe32(dst, static_cast<uint32_t>(8 + payload.size()));
    dst.insert(dst.end(), tag, tag + 4);
    dst.insert(dst.end(), payload.begin(), payload.end());
}
} // namespace

int main() {
    auto tmp_dir = std::filesystem::temp_directory_path() / "estagigram_test_cache_codecs";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    // 1. Cache LRU (TC-UNIT-CACHE-01..03)
    Database db;
    assert(db.open((tmp_dir / "cache.db").string()));
    CacheManager cm(db);
    assert(cm.setCacheLimitMb(32)); // minimo 32 MB
    assert(cm.setDownloadBaseDir("/accounts/1000/removable/sdcard/Estagigram"));
    assert(cm.downloadBaseDir() == "/accounts/1000/removable/sdcard/Estagigram");

    // Insere entradas simulando excesso > 32 MiB para disparar eviccao LRU preservando pinned
    for (int i = 0; i < 4; ++i) {
        std::string fpath = (tmp_dir / ("media_" + std::to_string(i) + ".bin")).string();
        FILE* f = std::fopen(fpath.c_str(), "wb");
        std::fwrite("xyz", 1, 3, f);
        std::fclose(f);

        MediaCacheEntry e;
        e.cache_key = "k" + std::to_string(i);
        e.media_kind = "photo";
        e.local_path = fpath;
        e.size_bytes = 12LL * 1024LL * 1024LL; // 12 MiB cada -> 48 MiB total > 32 MiB
        e.is_pinned = (i == 0); // item 0 fixado nao deve ser removido
        e.last_accessed_at = 100 + i;
        assert(db.upsertMediaCache(e));
    }
    int evicted = cm.evictLruIfNeeded();
    assert(evicted >= 2);
    assert(db.getMediaCache("k0").has_value());   // fixado preservado
    assert(!db.getMediaCache("k1").has_value());  // mais antigo nao fixado removido
    assert(cm.stats().total_bytes <= 32LL * 1024LL * 1024LL);

    // 2. Opus / Ogg round-trip + Waveform (TC-UNIT-AUDIO-01)
    WavData wav;
    wav.sample_rate = 48000;
    wav.channels = 1;
    wav.samples.resize(48000 / 2); // 0.5 segundo
    for (std::size_t i = 0; i < wav.samples.size(); ++i) {
        double s = std::sin(2.0 * 3.14159265 * 440.0 * static_cast<double>(i) / 48000.0);
        wav.samples[i] = static_cast<std::int16_t>(s * 18000.0);
    }
    auto wf = OpusCodec::computeWaveform(wav.samples, 32);
    assert(wf.size() == 32);
    assert(wf[0] > 10);

    std::string ogg_path = (tmp_dir / "voice.ogg").string();
    std::string wav_out = (tmp_dir / "voice_dec.wav").string();
    assert(OpusCodec::encodePcmToOggOpus(wav, ogg_path));
    assert(OpusCodec::decodeOggOpusToWav(ogg_path, wav_out));
    WavData decoded;
    assert(OpusCodec::readWavFile(wav_out, decoded));
    assert(decoded.sample_rate == 48000 && !decoded.samples.empty());

    // 3. WebP -> PNG + ThumbScaler (TC-UNIT-WEBP-01 / TC-UNIT-IMG-01)
    RgbaImage img;
    img.width = 1024;
    img.height = 512;
    img.pixels.resize(1024U * 512U * 4U);
    for (std::size_t i = 0; i < 1024U * 512U; ++i) {
        img.pixels[i * 4 + 0] = 42;
        img.pixels[i * 4 + 1] = 171;
        img.pixels[i * 4 + 2] = 238;
        img.pixels[i * 4 + 3] = 200; // alpha
    }
    auto scaled = ThumbScaler::scaleToFit(img, 512);
    assert(scaled.width == 512 && scaled.height == 256);

#ifdef ESTAGIGRAM_HAVE_WEBP
    uint8_t* webp_buf = nullptr;
    std::size_t webp_sz = WebPEncodeLosslessRGBA(scaled.pixels.data(), scaled.width, scaled.height, scaled.width * 4, &webp_buf);
    assert(webp_sz > 0 && webp_buf != nullptr);
    std::string webp_path = (tmp_dir / "sticker.webp").string();
    std::string png_path = (tmp_dir / "sticker.png").string();
    FILE* wf_out = std::fopen(webp_path.c_str(), "wb");
    std::fwrite(webp_buf, 1, webp_sz, wf_out);
    std::fclose(wf_out);
    WebPFree(webp_buf);

    assert(WebpCodec::convertWebpToPng(webp_path, png_path));
    assert(std::filesystem::file_size(png_path) > 32);
#endif

    // 4. Mp4Probe normal e fragmentado (TC-UNIT-MP4-01)
    std::vector<unsigned char> mvhd_payload(24, 0);
    pushBe32(mvhd_payload, 0); // overwrite trick abaixo
    mvhd_payload.assign(24, 0);
    mvhd_payload[12] = 0; mvhd_payload[13] = 0; mvhd_payload[14] = 0x03; mvhd_payload[15] = 0xE8; // timescale = 1000
    mvhd_payload[16] = 0; mvhd_payload[17] = 0; mvhd_payload[18] = 0x27; mvhd_payload[19] = 0x10; // duration = 10000 ms

    std::vector<unsigned char> moov_payload;
    pushBox(moov_payload, "mvhd", mvhd_payload);
    std::vector<unsigned char> mp4_norm;
    pushBox(mp4_norm, "ftyp", {'i','s','o','m'});
    pushBox(mp4_norm, "moov", moov_payload);

    auto r_norm = Mp4Probe::probeBytes(mp4_norm.data(), mp4_norm.size());
    assert(r_norm.valid && !r_norm.is_fragmented && r_norm.seek_supported && r_norm.duration_ms == 10000);

    std::vector<unsigned char> mp4_frag = mp4_norm;
    pushBox(mp4_frag, "moof", {0, 0, 0, 0});
    auto r_frag = Mp4Probe::probeBytes(mp4_frag.data(), mp4_frag.size());
    assert(r_frag.valid && r_frag.is_fragmented && !r_frag.seek_supported);

    db.close();
    std::filesystem::remove_all(tmp_dir);
    std::printf("test_cache_and_codecs: OK\n");
    return 0;
}
