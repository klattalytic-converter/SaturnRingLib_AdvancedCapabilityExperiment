// Minimal WAV reader and writer: 16-bit PCM, any channel count.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace srldsp {

struct Wav {
    int rate = 44100;
    int channels = 1;
    std::vector<int16_t> data;   // interleaved
    size_t frames() const { return channels ? data.size() / (size_t)channels : 0; }
};

bool readWav(const std::string &path, Wav &w, std::string &err);
bool writeWav(const std::string &path, const Wav &w, std::string &err);

} // namespace srldsp
