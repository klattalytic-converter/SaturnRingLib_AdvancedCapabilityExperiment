#include "scu_cli.hpp"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include "scu.hpp"

namespace srldsp {
namespace {

bool readAll(const std::string &path, std::string &out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool writeAll(const std::string &path, const void *d, size_t n)
{
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write((const char *)d, (std::streamsize)n);
    return (bool)f;
}

std::string base(const std::string &p)
{
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

std::string stemOf(const std::string &p)
{
    std::string b = base(p);
    size_t d = b.find_last_of('.');
    return d == std::string::npos ? b : b.substr(0, d);
}

bool ends(const std::string &s, const char *suf)
{
    size_t n = std::char_traits<char>::length(suf);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++)
        if (std::tolower((unsigned char)s[s.size() - n + i]) != suf[i]) return false;
    return true;
}

std::vector<uint8_t> bigEndian(const std::vector<uint32_t> &w)
{
    std::vector<uint8_t> b;
    for (uint32_t x : w) { b.push_back(uint8_t(x >> 24)); b.push_back(uint8_t(x >> 16)); b.push_back(uint8_t(x >> 8)); b.push_back(uint8_t(x)); }
    return b;
}

} // namespace

bool isScuFile(const std::string &path) { return ends(path, ".udsp") || ends(path, ".asm"); }

int scuMain(const ScuArgs &a)
{
    if (a.cmd == "disasm") {
        std::string raw;
        if (!readAll(a.file, raw)) { std::fprintf(stderr, "srldspc: cannot read %s\n", a.file.c_str()); return 1; }
        std::string text = "; Disassembled from " + base(a.file) + " by srldspc\n";
        for (size_t i = 0; i + 3 < raw.size(); i += 4) {
            uint32_t w = (uint32_t(uint8_t(raw[i])) << 24) | (uint32_t(uint8_t(raw[i + 1])) << 16) | (uint32_t(uint8_t(raw[i + 2])) << 8) | uint8_t(raw[i + 3]);
            text += scu::disasm(w) + "\n";
        }
        if (a.output.empty()) std::fwrite(text.data(), 1, text.size(), stdout);
        else if (!writeAll(a.output, text.data(), text.size())) { std::fprintf(stderr, "srldspc: cannot write %s\n", a.output.c_str()); return 1; }
        return 0;
    }
    std::string src;
    if (!readAll(a.file, src)) { std::fprintf(stderr, "srldspc: cannot read %s\n", a.file.c_str()); return 1; }
    Diags diags(a.file);
    udsp::Program p;
    udsp::compile(src, ends(a.file, ".asm"), stemOf(a.file), a.defs, diags, p);
    diags.print(stderr, !a.quiet);
    if (diags.errors()) return 1;

    if (a.cmd == "check") {
        std::printf("%s: ok, %zu of %d words\n", a.file.c_str(), p.words.size(), scu::kProgWords);
        return 0;
    }
    if (a.cmd == "report") {
        int n[9] = {};
        for (uint32_t w : p.words) ++n[(int)scu::decode(w).kind];
        std::printf("%s: %zu of %d program words\n", a.file.c_str(), p.words.size(), scu::kProgWords);
        std::printf("  ALU/move words %d, MVI %d, DMA %d, JMP %d, BTM %d, LPS %d, END %d, ENDI %d\n", n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7]);
        return 0;
    }
    if (a.cmd == "build") {
        std::string dir = a.output.empty() ? "." : a.output;
        std::string lst = udsp::listing(p), hdr = udsp::header(p, base(a.file));
        std::vector<uint8_t> bin = bigEndian(p.words);
        if (!writeAll(dir + "/" + p.name + ".lst", lst.data(), lst.size()) || !writeAll(dir + "/" + p.name + ".bin", bin.data(), bin.size()) ||
            !writeAll(dir + "/" + base(a.file) + ".h", hdr.data(), hdr.size())) {
            std::fprintf(stderr, "srldspc: cannot write into %s\n", dir.c_str());
            return 1;
        }
        return 0;
    }
    if (a.cmd == "run") {
        scu::Sim sim;
        sim.load(p.words);
        scu::Region &mem = sim.addRegion(a.memBase, a.memSize);
        for (const std::string &l : a.loads) {
            size_t c = l.find(':');
            if (c == std::string::npos) { std::fprintf(stderr, "srldspc: --load wants ADDR:FILE\n"); return 1; }
            uint32_t at = (uint32_t)std::strtoul(l.substr(0, c).c_str(), nullptr, 0);
            std::string raw;
            if (!readAll(l.substr(c + 1), raw)) { std::fprintf(stderr, "srldspc: cannot read %s\n", l.substr(c + 1).c_str()); return 1; }
            if (at < a.memBase || uint64_t(at - a.memBase) + raw.size() > mem.bytes.size()) { std::fprintf(stderr, "srldspc: --load %s does not fit the memory (0x%08x, %u bytes)\n", l.c_str(), a.memBase, a.memSize); return 1; }
            for (size_t i = 0; i < raw.size(); i++) mem.bytes[at - a.memBase + i] = (uint8_t)raw[i];
        }
        scu::Result r = sim.run(a.maxSteps);
        if (!r.ok) std::fprintf(stderr, "%s: simulation stopped: %s\n", a.file.c_str(), r.error.c_str());
        for (const std::string &n : r.notes) std::fprintf(stderr, "%s: note: %s\n", a.file.c_str(), n.c_str());
        std::printf("%s: %llu instructions, %llu DMA words, %s\n", a.file.c_str(), (unsigned long long)r.instructions,
                    (unsigned long long)r.dmaWords, r.ok ? (r.endi ? "ended with ENDI" : "ended with END") : "did not finish");
        for (const std::string &q : a.rams) {
            unsigned bank = 0, start = 0, count = 1;
            if (std::sscanf(q.c_str(), "%u:%u:%u", &bank, &start, &count) < 2 || bank > 3 || start + count > scu::kBankWords) {
                std::fprintf(stderr, "srldspc: --ram wants BANK:START:COUNT inside RAM0..RAM3 (64 words each)\n");
                return 1;
            }
            for (unsigned i = 0; i < count; i++)
                std::printf("ram%u[%u] = %d (0x%08x)\n", bank, start + i, (int)sim.ram[bank][start + i], sim.ram[bank][start + i]);
        }
        for (const std::string &d : a.dumps) {
            size_t c1 = d.find(':'), c2 = c1 == std::string::npos ? c1 : d.find(':', c1 + 1);
            if (c2 == std::string::npos) { std::fprintf(stderr, "srldspc: --dump wants ADDR:BYTES:FILE\n"); return 1; }
            uint32_t at = (uint32_t)std::strtoul(d.substr(0, c1).c_str(), nullptr, 0);
            uint32_t len = (uint32_t)std::strtoul(d.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 0);
            if (at < a.memBase || uint64_t(at - a.memBase) + len > mem.bytes.size()) { std::fprintf(stderr, "srldspc: --dump %s is outside the memory\n", d.c_str()); return 1; }
            if (!writeAll(d.substr(c2 + 1), &mem.bytes[at - a.memBase], len)) { std::fprintf(stderr, "srldspc: cannot write %s\n", d.substr(c2 + 1).c_str()); return 1; }
        }
        return r.ok ? 0 : 1;
    }
    std::fprintf(stderr, "srldspc: %s does not take an .udsp file\n", a.cmd.c_str());
    return 2;
}

} // namespace srldsp
