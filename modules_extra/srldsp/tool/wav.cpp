#include "wav.hpp"
#include <cstdio>
#include <cstring>

namespace srldsp {

namespace {
uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
void wr32(std::vector<uint8_t> &v, uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((uint8_t)(x >> (8 * i))); }
void wr16(std::vector<uint8_t> &v, uint16_t x) { v.push_back((uint8_t)x); v.push_back((uint8_t)(x >> 8)); }
} // namespace

bool readWav(const std::string &path, Wav &w, std::string &err)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) { err = "cannot open " + path; return false; }
    std::vector<uint8_t> b;
    uint8_t buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    std::fclose(f);
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) {
        err = path + " is not a WAV file";
        return false;
    }
    size_t p = 12;
    bool haveFmt = false;
    int bits = 0, format = 0;
    while (p + 8 <= b.size()) {
        uint32_t len = rd32(&b[p + 4]);
        const uint8_t *c = &b[p + 8];
        if (!std::memcmp(&b[p], "fmt ", 4) && p + 8 + 16 <= b.size()) {
            format = rd16(c);
            w.channels = rd16(c + 2);
            w.rate = (int)rd32(c + 4);
            bits = rd16(c + 14);
            haveFmt = true;
        } else if (!std::memcmp(&b[p], "data", 4)) {
            if (!haveFmt || format != 1 || bits != 16 || w.channels < 1) {
                err = "only 16-bit PCM WAV files are supported";
                return false;
            }
            size_t avail = b.size() - (p + 8);
            size_t take = len < avail ? len : avail;
            w.data.resize(take / 2);
            for (size_t i = 0; i < w.data.size(); i++) w.data[i] = (int16_t)rd16(c + i * 2);
            return true;
        }
        p += 8 + len + (len & 1);
    }
    err = "no data chunk in " + path;
    return false;
}

bool writeWav(const std::string &path, const Wav &w, std::string &err)
{
    std::vector<uint8_t> v;
    uint32_t dataBytes = (uint32_t)(w.data.size() * 2);
    v.insert(v.end(), {'R', 'I', 'F', 'F'});
    wr32(v, 36 + dataBytes);
    v.insert(v.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    wr32(v, 16);
    wr16(v, 1);
    wr16(v, (uint16_t)w.channels);
    wr32(v, (uint32_t)w.rate);
    wr32(v, (uint32_t)(w.rate * w.channels * 2));
    wr16(v, (uint16_t)(w.channels * 2));
    wr16(v, 16);
    v.insert(v.end(), {'d', 'a', 't', 'a'});
    wr32(v, dataBytes);
    for (int16_t s : w.data) wr16(v, (uint16_t)s);
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) { err = "cannot write " + path; return false; }
    bool ok = std::fwrite(v.data(), 1, v.size(), f) == v.size();
    std::fclose(f);
    if (!ok) err = "short write to " + path;
    return ok;
}

} // namespace srldsp
