/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace estagigram::core {

struct WavData {
    int sample_rate{48000};
    int channels{1};
    std::vector<std::int16_t> samples{};
};

struct RgbaImage {
    int width{0};
    int height{0};
    std::vector<unsigned char> pixels{}; // RGBA8888 (width * height * 4)
};

class OpusCodec {
public:
    static bool writeWavFile(const std::string& path, const WavData& wav);
    static bool readWavFile(const std::string& path, WavData& out_wav);

    // Gera 32 barras normalizadas [0..31] para exibicao na bolha de voz
    static std::vector<int> computeWaveform(const std::vector<std::int16_t>& samples, int bars = 32);

    // Codifica PCM 48 kHz -> container OGG/Opus (.ogg) e decodifica .ogg -> WAV PCM 48 kHz
    static bool encodePcmToOggOpus(const WavData& wav, const std::string& ogg_path, int bitrate = 24000);
    static bool decodeOggOpusToWav(const std::string& ogg_path, const std::string& wav_path);
};

class WebpCodec {
public:
    static bool decodeFileToRgba(const std::string& webp_path, RgbaImage& out_img);
    static bool writeRgbaAsPng(const RgbaImage& img, const std::string& png_path);
    static bool convertWebpToPng(const std::string& webp_path, const std::string& png_path);
};

class ThumbScaler {
public:
    static RgbaImage scaleToFit(const RgbaImage& src, int max_dim = 512);
};

} // namespace estagigram::core
