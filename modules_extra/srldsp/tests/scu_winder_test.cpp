// Runs winder.asm and winder2.asm (built to .bin by srldspc) on the SCU simulator and compares the memory they leave
// with a C model of the algorithm written from the comments in the .asm files.
//   scu_winder_test winder.bin winder2.bin [cases]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include "../tool/scu.hpp"

using namespace srldsp;

namespace {

constexpr uint32_t kBase = 0x06000000u;
constexpr uint32_t kSize = 0x10000u;
constexpr uint32_t kInput = kBase + 0x100, kVerts = kBase + 0x400, kPortals = kBase + 0x4000, kReport = kBase + 0x8000;

uint64_t rngState = 0x9E3779B97F4A7C15ull;
uint32_t rnd()
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 7;
    rngState ^= rngState << 17;
    return uint32_t(rngState >> 16);
}
int32_t small(int r) { return int32_t(rnd() % uint32_t(2 * r + 1)) - r; }

std::vector<uint32_t> readWords(const char *path)
{
    std::ifstream f(path, std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<uint32_t> w;
    for (size_t i = 0; i + 3 < raw.size(); i += 4)
        w.push_back(uint32_t(uint8_t(raw[i])) << 24 | uint32_t(uint8_t(raw[i + 1])) << 16 | uint32_t(uint8_t(raw[i + 2])) << 8 | uint8_t(raw[i + 3]));
    return w;
}

struct Image {
    std::vector<uint8_t> b = std::vector<uint8_t>(kSize, 0);
    uint32_t &at(uint32_t addr)   // host-endian access for the model; converted when copied
    {
        return *reinterpret_cast<uint32_t *>(&b[addr - kBase]);
    }
    uint32_t get(uint32_t addr) const
    {
        const uint8_t *q = &b[addr - kBase];
        return uint32_t(q[0]) << 24 | uint32_t(q[1]) << 16 | uint32_t(q[2]) << 8 | q[3];
    }
    void put(uint32_t addr, uint32_t v)
    {
        uint8_t *q = &b[addr - kBase];
        q[0] = uint8_t(v >> 24); q[1] = uint8_t(v >> 16); q[2] = uint8_t(v >> 8); q[3] = uint8_t(v);
    }
};

int32_t side(int32_t px, int32_t py, int32_t ax, int32_t ay, int32_t bx, int32_t by, bool back)
{
    // 32-bit wrap-around everywhere: the DSP keeps the low word of each product and subtracts in 32 bits.
    uint32_t left = uint32_t(uint32_t(py) - uint32_t(ay)) * uint32_t(uint32_t(bx) - uint32_t(ax));
    uint32_t right = uint32_t(uint32_t(px) - uint32_t(ax)) * uint32_t(uint32_t(by) - uint32_t(ay));
    // The comments in winder.asm say "not backfaced: left - right". The code does the opposite: it jumps to the
    // right - left path when bit 0 of the type word is clear (AND gives zero, JMP Z is taken). The model follows the code.
    return int32_t(back ? left - right : right - left);
}

// winder.asm: every vertex against `portals` portals. winder2.asm: every vertex against the first portal; the portal's
// active bit is tested once, before any vertex; flags are written per vertex.
void model(Image &m, bool winder2)
{
    const uint32_t count = m.get(kInput);
    const uint32_t portals = m.get(kInput + 4);
    const uint32_t f2 = m.get(kInput + 8), f3 = m.get(kInput + 12);
    uint32_t hits = 0;
    if (winder2 && !(m.get(kPortals + 13 * 4) & 0x100)) {
        m.put(kReport, 1);
        m.put(kReport + 4, 0);
        return;
    }
    for (int32_t v = 0; v < int32_t(count); ++v) {
        const uint32_t va = kVerts + uint32_t(v) * 16;
        const int32_t px = int32_t(m.get(va)), py = int32_t(m.get(va + 4)), pz = int32_t(m.get(va + 8));
        uint32_t flag = m.get(va + 12);
        uint32_t n = winder2 ? 1 : portals;
        for (uint32_t pi = 0; pi < n; ++pi) {
            const uint32_t pa = kPortals + pi * 56;
            int32_t q[12];
            for (int i = 0; i < 12; ++i) q[i] = int32_t(m.get(pa + uint32_t(i) * 4));
            const int32_t depth = int32_t(m.get(pa + 48));
            const uint32_t type = m.get(pa + 52);
            if (!(type & 0x100)) continue;
            // winder.asm leaves CT1 at 13 where the depth test reads RAM1[12], so it compares z with the type word instead
            // of the depth (winder2.asm sets CT1 to 12 and compares with the depth). The model follows the code.
            const int32_t limit = winder2 ? depth : int32_t(type);
            if (int32_t(uint32_t(pz) - uint32_t(limit)) < 0) { flag |= f2; continue; }
            const bool portal = type & 0x200, back = type & 1;
            bool outside = false;
            for (int e = 0; e < 4 && !outside; ++e) {
                const int a = e * 3, b = ((e + 1) % 4) * 3;
                const int32_t s = side(px, py, q[a], q[a + 1], q[b], q[b + 1], back);
                if (portal) { if (s < 0) flag |= m.get(kInput + 16 + uint32_t(e) * 4); }
                else if (s < 0) outside = true;
            }
            if (portal || outside) flag |= f2;
            else { flag |= f3; ++hits; }
        }
        m.put(va + 12, flag);
    }
    m.put(kReport, 1);
    m.put(kReport + 4, hits);
}

bool oneCase(const std::vector<uint32_t> &prog, bool winder2, int caseNo, Image &init, scu::Result &res, Image &got)
{
    scu::Sim sim;
    std::vector<uint32_t> w = prog;
    const uint32_t addr[4] = {kInput, kVerts, kPortals, kReport};
    for (int i = 0; i < 4; ++i) w[size_t(i + 1)] = 0x84000000u | ((addr[i] >> 3) & 0x1FFFFFFu);
    sim.load(w);
    scu::Region &r = sim.addRegion(kBase, kSize);
    r.bytes = init.b;
    res = sim.run(2000000);
    got.b = r.bytes;
    (void)caseNo; (void)winder2;
    return res.ok;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: scu_winder_test winder.bin winder2.bin [cases]\n"); return 2; }
    const int cases = argc > 3 ? std::atoi(argv[3]) : 1000;
    int bad = 0;
    for (int which = 0; which < 2; ++which) {
        std::vector<uint32_t> prog = readWords(argv[1 + which]);
        uint64_t totalInsn = 0;
        int mism = 0, hitsTotal = 0, sim = 0;
        for (int c = 0; c < cases; ++c) {
            Image init;
            const int V = (c % 50 == 0) ? 0 : int(rnd() % 13);
            const int P = int(rnd() % 7);
            init.put(kInput, uint32_t(V));
            init.put(kInput + 4, uint32_t(which ? 0 : P));
            for (int i = 2; i < 8; ++i) init.put(kInput + uint32_t(i) * 4, rnd() & 0xFFFF ? (1u << (i + 8)) : 0u);
            const int range = (c % 4 == 3) ? 0 : 60;
            auto coord = [&] { return range ? small(range) : int32_t(rnd()); };
            for (int v = 0; v < V; ++v) {
                init.put(kVerts + uint32_t(v) * 16, uint32_t(coord()));
                init.put(kVerts + uint32_t(v) * 16 + 4, uint32_t(coord()));
                init.put(kVerts + uint32_t(v) * 16 + 8, uint32_t(range ? small(30) : int32_t(rnd())));
                init.put(kVerts + uint32_t(v) * 16 + 12, rnd() & 1 ? 0u : (1u << (rnd() % 8)));
            }
            const int PN = which ? 1 : P;
            for (int p = 0; p < PN; ++p) {
                const uint32_t pa = kPortals + uint32_t(p) * 56;
                // Axis-aligned-ish quads around the origin so vertices land inside and outside.
                const int h = range ? 15 + int(rnd() % 40) : 0;
                const int32_t qx[4] = {-h, h, h, -h}, qy[4] = {-h, -h, h, h};
                for (int k = 0; k < 4; ++k) {
                    init.put(pa + uint32_t(k) * 12, uint32_t(range ? qx[k] + small(3) : int32_t(rnd())));
                    init.put(pa + uint32_t(k) * 12 + 4, uint32_t(range ? qy[k] + small(3) : int32_t(rnd())));
                    init.put(pa + uint32_t(k) * 12 + 8, rnd());
                }
                init.put(pa + 48, uint32_t(range ? small(25) : int32_t(rnd())));
                uint32_t type = (rnd() % 5 ? 0x100u : 0u) | (rnd() & 1 ? 0x200u : 0u) | (rnd() & 1 ? 1u : 0u) | ((rnd() & 0xFFFF) << 16);
                init.put(pa + 52, type);
            }
            Image want = init, got;
            model(want, which == 1);
            scu::Result res;
            if (!oneCase(prog, which == 1, c, init, res, got)) {
                std::printf("case %d (%s): simulator stopped: %s\n", c, which ? "winder2" : "winder", res.error.c_str());
                ++bad;
                break;
            }
            ++sim;
            totalInsn += res.instructions;
            hitsTotal += int(want.get(kReport + 4));
            if (got.b != want.b) {
                if (++mism <= 3) {
                    for (uint32_t i = 0; i < kSize; i += 4)
                        if (std::memcmp(&got.b[i], &want.b[i], 4)) {
                            std::printf("case %d (%s): first difference at 0x%08x: sim %08x model %08x (V=%d P=%d)\n", c, which ? "winder2" : "winder",
                                        kBase + i, got.get(kBase + i), want.get(kBase + i), V, P);
                            break;
                        }
                }
            }
        }
        std::printf("%s: %d cases run, %d differ from the C model, %d vertices clipped in (all cases), %.0f instructions per case\n", which ? "winder2" : "winder",
                    sim, mism, hitsTotal, sim ? double(totalInsn) / sim : 0.0);
        bad += mism;
    }
    return bad ? 1 : 0;
}
