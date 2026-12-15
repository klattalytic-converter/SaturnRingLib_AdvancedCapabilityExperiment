#include "scu.hpp"
#include <cstdio>
#include <cstring>

namespace srldsp::scu {
namespace {

constexpr int64_t kMask48 = (int64_t(1) << 48) - 1;

int64_t sext48(int64_t v)
{
    v &= kMask48;
    return (v & (int64_t(1) << 47)) ? v - (int64_t(1) << 48) : v;
}

int32_t sext(uint32_t v, int bits)
{
    uint32_t m = 1u << (bits - 1);
    v &= (m << 1) - 1;
    return int32_t((v ^ m) - m);
}

const char *kRamNames[8] = {"m0", "m1", "m2", "m3", "mc0", "mc1", "mc2", "mc3"};
const char *kD1Dst[16] = {"mc0", "mc1", "mc2", "mc3", "rx", "pl", "ra0", "wa0", nullptr, nullptr, "lop", "top", "ct0", "ct1", "ct2", "ct3"};
const char *kMviDst[16] = {"mc0", "mc1", "mc2", "mc3", "rx", "pl", "ra0", "wa0", nullptr, nullptr, "lop", nullptr, "pc", nullptr, nullptr, nullptr};
const char *kAlu[16] = {nullptr, "and", "or", "xor", "add", "sub", "ad2", nullptr, "sr", "rr", "sl", "rl", nullptr, nullptr, nullptr, "rl8"};
const int kDmaAdd[8] = {0, 1, 2, 4, 8, 16, 32, 64};

const char *condName(uint32_t w)
{
    bool n = (w >> 24) & 1;
    uint32_t f = (w >> 19) & 0xF;   // bit 3 t0 (22), bit 2 c (21), bit 1 s (20), bit 0 z (19)
    switch (f) {
    case 1: return n ? "z" : "nz";
    case 2: return n ? "s" : "ns";
    case 4: return n ? "c" : "nc";
    case 8: return n ? "t0" : "nt0";
    case 3: return n ? "zs" : "nzs";
    default: return nullptr;
    }
}

} // namespace

Insn decode(uint32_t w)
{
    Insn in;
    switch (w >> 30) {
    case 0: in.kind = Kind::Op; break;
    case 2: {
        in.kind = Kind::Mvi;
        uint32_t dst = (w >> 26) & 0xF;
        if (!kMviDst[dst]) { in.kind = Kind::Bad; break; }
        if (dst == 12) {
            in.transfersControl = true;
            if (!((w >> 25) & 1)) { in.hasTarget = true; in.target = int(w & 0x1FFFFFF) & 0xFFFFFF; }
        }
        break;
    }
    case 3:
        switch ((w >> 28) & 3) {
        case 0:
            in.kind = Kind::Dma;
            in.dmaToProgram = !((w >> 12) & 1) && ((w >> 8) & 7) == 4;
            in.dmaCountImm = !((w >> 13) & 1);
            in.dmaCount = int(w & 0xFF);
            break;
        case 1:
            in.kind = Kind::Jmp;
            in.transfersControl = true;
            in.hasTarget = true;
            in.target = int(w & 0xFF);
            break;
        default:
            switch ((w >> 27) & 3) {
            case 0: in.kind = Kind::Btm; in.transfersControl = true; break;
            case 1: in.kind = Kind::Lps; break;
            case 2: in.kind = Kind::End; break;
            default: in.kind = Kind::Endi; break;
            }
        }
        break;
    default: break;
    }
    return in;
}

std::string disasm(uint32_t w)
{
    char buf[96];
    auto invalid = [&] {
        std::snprintf(buf, sizeof buf, "; invalid 0x%08x", w);
        return std::string(buf);
    };
    switch (w >> 30) {
    case 0: {
        std::string s;
        uint32_t op = (w >> 26) & 0xF;
        if (op) {
            if (!kAlu[op]) return invalid();
            s += kAlu[op];
        }
        auto add = [&](const std::string &t) { if (!s.empty()) s += "  "; s += t; };
        if ((w >> 25) & 1) add(std::string("mov ") + kRamNames[(w >> 20) & 7] + ",x");
        uint32_t xp = (w >> 23) & 3;
        if (xp == 2) add("mov mul,p");
        else if (xp == 3) add(std::string("mov ") + kRamNames[(w >> 20) & 7] + ",p");
        else if (xp == 1) return invalid();
        if ((w >> 19) & 1) add(std::string("mov ") + kRamNames[(w >> 14) & 7] + ",y");
        uint32_t ya = (w >> 17) & 3;
        if (ya == 1) add("clr a");
        else if (ya == 2) add("mov alu,a");
        else if (ya == 3) add(std::string("mov ") + kRamNames[(w >> 14) & 7] + ",a");
        uint32_t d1m = (w >> 12) & 3;
        if (d1m == 1) {
            uint32_t dst = (w >> 8) & 0xF;
            if (!kD1Dst[dst]) return invalid();
            std::snprintf(buf, sizeof buf, "mov %d,%s", sext(w, 8), kD1Dst[dst]);
            add(buf);
        } else if (d1m == 3) {
            uint32_t dst = (w >> 8) & 0xF, src = w & 0xF;
            if (!kD1Dst[dst]) return invalid();
            const char *sn = src < 8 ? kRamNames[src] : src == 9 ? "all" : src == 10 ? "alh" : nullptr;
            if (!sn) return invalid();
            add(std::string("mov ") + sn + "," + kD1Dst[dst]);
        } else if (d1m == 2) {
            return invalid();
        }
        return s.empty() ? "nop" : s;
    }
    case 2: {
        uint32_t dst = (w >> 26) & 0xF;
        if (!kMviDst[dst]) return invalid();
        if (!((w >> 25) & 1)) {
            std::snprintf(buf, sizeof buf, "mvi %d,%s", sext(w, 25), kMviDst[dst]);
            return buf;
        }
        const char *c = condName(w);
        if (!c) return invalid();
        std::snprintf(buf, sizeof buf, "mvi %d,%s,%s", sext(w, 19), kMviDst[dst], c);
        return buf;
    }
    default:
        break;
    }
    Insn in = decode(w);
    switch (in.kind) {
    case Kind::Jmp: {
        if (!((w >> 25) & 1)) {
            std::snprintf(buf, sizeof buf, "jmp %u", w & 0xFF);
            return buf;
        }
        const char *c = condName(w);
        if (!c) return invalid();
        std::snprintf(buf, sizeof buf, "jmp %s,%u", c, w & 0xFF);
        return buf;
    }
    case Kind::Dma: {
        bool hold = (w >> 14) & 1;
        int add = kDmaAdd[(w >> 15) & 7];
        bool toD0 = (w >> 12) & 1;
        uint32_t ram = (w >> 8) & 7;
        std::string ramName;
        if (!toD0 && ram == 4) ramName = "prg";
        else if (ram < 4) ramName = std::string("mc") + char('0' + ram);
        else return invalid();
        std::string cnt;
        if ((w >> 13) & 1) cnt = std::string((w >> 2) & 1 ? "mc" : "m") + char('0' + (w & 3));
        else cnt = std::to_string(w & 0xFF);
        std::snprintf(buf, sizeof buf, "dma%s%d ", hold ? "h" : "", add);
        return std::string(buf) + (toD0 ? ramName + ",d0," : "d0," + ramName + ",") + cnt;
    }
    case Kind::Btm: return "btm";
    case Kind::Lps: return "lps";
    case Kind::End: return "end";
    case Kind::Endi: return "endi";
    default: return invalid();
    }
}

// ---- checker ------------------------------------------------------------------------------------------------------

void check(const std::vector<uint32_t> &words, Diags &diags, const std::vector<Loc> &at, const CheckOptions &opt)
{
    auto loc = [&](size_t i) { return i < at.size() ? at[i] : Loc{}; };
    const size_t n = words.size();
    if (n == 0) {
        diags.error({}, "the program is empty");
        return;
    }
    if (int(n) > opt.maxWords)
        diags.error(loc(size_t(opt.maxWords)), "the program has " + std::to_string(n) + " words; program RAM holds " +
                    std::to_string(opt.maxWords));
    bool haveEnd = false;
    for (size_t i = 0; i < n; ++i) {
        uint32_t w = words[i];
        std::string text = disasm(w);
        if (text.rfind("; invalid", 0) == 0) {
            diags.error(loc(i), "word " + std::to_string(i) + " is not a valid SCU DSP instruction (0x" + [&] {
                char b[16]; std::snprintf(b, sizeof b, "%08x", w); return std::string(b); }() + ")");
            continue;
        }
        Insn in = decode(w);
        if (in.kind == Kind::End || in.kind == Kind::Endi) haveEnd = true;
        if (in.hasTarget && in.kind == Kind::Jmp && in.target >= int(n))
            diags.error(loc(i), "jump to word " + std::to_string(in.target) + ", the program has " + std::to_string(n) + " words");
        if (in.kind == Kind::Mvi && in.transfersControl && in.hasTarget && !((w >> 25) & 1) && in.target >= int(n))
            diags.error(loc(i), "mvi to PC with target " + std::to_string(in.target) + ", the program has " + std::to_string(n) + " words");
        if (in.transfersControl) {
            if (i + 1 >= n) {
                if (in.kind == Kind::Btm)
                    diags.warn(loc(i), "BTM is the last word: the word after it (old program RAM) would run as its delay slot");
                else
                    diags.error(loc(i), "a jump needs a delay slot: the word after it executes before the jump takes effect");
            } else {
                Insn slot = decode(words[i + 1]);
                if (slot.transfersControl || slot.kind == Kind::Lps)
                    diags.error(loc(i + 1), "a jump, branch or loop in the delay slot of the jump at word " + std::to_string(i) +
                                " has undefined behaviour");
                else if (slot.kind == Kind::End || slot.kind == Kind::Endi)
                    diags.warn(loc(i + 1), "END in a delay slot: whether the jump still happens is not defined");
            }
        }
        if (in.kind == Kind::Lps && i + 1 < n) {
            Insn body = decode(words[i + 1]);
            if (body.transfersControl || body.kind == Kind::Lps || body.kind == Kind::End || body.kind == Kind::Endi || body.kind == Kind::Dma)
                diags.warn(loc(i + 1), "the instruction repeated by LPS should be a plain data-move or ALU word");
        }
        if (in.kind == Kind::Lps && i + 1 >= n)
            diags.error(loc(i), "LPS needs the word it repeats after it");
        if (in.kind == Kind::Dma) {
            if (in.dmaCountImm && in.dmaCount > kBankWords && !in.dmaToProgram)
                diags.warn(loc(i), "DMA of " + std::to_string(in.dmaCount) + " words: data RAM banks hold 64, CT wraps and overwrites the start");
            if (in.dmaCountImm && in.dmaCount == 0)
                diags.warn(loc(i), "DMA with a count of 0 moves nothing");
        }
    }
    if (!haveEnd)
        diags.error(loc(n - 1), "no END or ENDI: the program never stops");
    else {
        Insn last = decode(words[n - 1]);
        bool stops = last.kind == Kind::End || last.kind == Kind::Endi || (last.kind == Kind::Jmp && !((words[n - 1] >> 25) & 1)) || last.kind == Kind::Btm;
        if (!stops && n >= 2) {
            Insn prev = decode(words[n - 2]);
            bool slotEnds = (prev.kind == Kind::Jmp && !((words[n - 2] >> 25) & 1));   // jmp then its slot as last word
            if (!slotEnds)
                diags.warn(loc(n - 1), "the last word is not END or an unconditional jump: execution would run on into old program RAM");
        } else if (!stops) {
            diags.warn(loc(n - 1), "the last word is not END or an unconditional jump");
        }
    }
}

// ---- simulator ----------------------------------------------------------------------------------------------------

Sim::Sim() { reset(); }

void Sim::load(const std::vector<uint32_t> &words)
{
    std::memset(prog_, 0, sizeof prog_);
    for (size_t i = 0; i < words.size() && i < size_t(kProgWords); ++i) prog_[i] = words[i];
}

void Sim::reset()
{
    std::memset(ram, 0, sizeof ram);
    std::memset(ct, 0, sizeof ct);
    pc = top = 0; lop = 0; rx = ry = 0; p = ac = alu = 0; ra0 = wa0 = 0;
    fz = fs = fc = ft0 = false;
    pending_ = {};
    lpsBack_ = false;
}

Region &Sim::addRegion(uint32_t base, uint32_t bytes)
{
    regions_.push_back({base, std::vector<uint8_t>(bytes, 0)});
    return regions_.back();
}

bool Sim::readWord(uint32_t a, uint32_t &out) const
{
    for (const Region &r : regions_)
        if (a >= r.base && uint64_t(a) + 4 <= uint64_t(r.base) + r.bytes.size() && !(a & 3)) {
            const uint8_t *q = &r.bytes[a - r.base];
            out = uint32_t(q[0]) << 24 | uint32_t(q[1]) << 16 | uint32_t(q[2]) << 8 | q[3];
            return true;
        }
    return false;
}

bool Sim::writeWord(uint32_t a, uint32_t v)
{
    for (Region &r : regions_)
        if (a >= r.base && uint64_t(a) + 4 <= uint64_t(r.base) + r.bytes.size() && !(a & 3)) {
            uint8_t *q = &r.bytes[a - r.base];
            q[0] = uint8_t(v >> 24); q[1] = uint8_t(v >> 16); q[2] = uint8_t(v >> 8); q[3] = uint8_t(v);
            return true;
        }
    return false;
}

bool Sim::cond(uint32_t w) const
{
    bool any = (((w >> 22) & 1) && ft0) || (((w >> 21) & 1) && fc) || (((w >> 20) & 1) && fs) || (((w >> 19) & 1) && fz);
    return any == bool((w >> 24) & 1);
}

namespace {
struct Acc {
    uint8_t incMask = 0;
};
}

bool Sim::step(Result &r)
{
    const uint8_t cur = pc;
    auto fail = [&](const std::string &m) {
        char b[64];
        std::snprintf(b, sizeof b, " (word %u)", unsigned(cur));
        r.error = m + b;
        return false;
    };
    const uint32_t w = prog_[cur];
    pc = uint8_t(pc + 1);
    const bool lpsBack = lpsBack_;
    lpsBack_ = false;
    const bool jumpNow = pending_.jump;
    const uint8_t jumpTo = pending_.to;
    pending_.jump = false;
    ++r.instructions;
    Acc acc;
    auto rd = [&](uint32_t src) -> uint32_t {      // data RAM source 0..7: m0..m3, mc0..mc3
        uint32_t b = src & 3;
        if (src & 4) acc.incMask |= uint8_t(1u << b);
        return ram[b][ct[b] & 63];
    };
    bool newJump = false;
    uint8_t newTo = 0;

    switch (w >> 30) {
    case 0: {
        const uint32_t op = (w >> 26) & 0xF;
        int64_t aluNew = alu;
        bool nfz = fz, nfs = fs, nfc = fc;
        if (op) {
            if (!kAlu[op]) return fail("invalid ALU operation");
            const uint32_t acl = uint32_t(ac), pl = uint32_t(p);
            const int64_t ach = ac >> 32;
            uint32_t res = 0;
            bool c = false;
            switch (op) {
            case 1: res = acl & pl; break;
            case 2: res = acl | pl; break;
            case 3: res = acl ^ pl; break;
            case 4: { uint64_t s = uint64_t(acl) + pl; res = uint32_t(s); c = s >> 32; break; }
            case 5: res = acl - pl; c = acl < pl; break;
            case 6: {
                int64_t s = sext48(ac + p);
                aluNew = s;
                c = ((uint64_t(ac) & kMask48) + (uint64_t(p) & kMask48)) >> 48;
                nfz = (s & kMask48) == 0; nfs = s < 0; nfc = c;
                break;
            }
            case 8: res = uint32_t(int32_t(acl) >> 1); c = acl & 1; break;
            case 9: res = (acl >> 1) | (acl << 31); c = acl & 1; break;
            case 10: res = acl << 1; c = acl >> 31; break;
            case 11: res = (acl << 1) | (acl >> 31); c = acl >> 31; break;
            case 15: res = (acl << 8) | (acl >> 24); c = (acl >> 24) & 1; break;
            }
            if (op != 6) {
                aluNew = sext48((ach << 32) | res);
                nfz = res == 0; nfs = res >> 31; nfc = c;
            }
        }
        // X bus
        int32_t rxNew = rx;
        int64_t pNew = p;
        if ((w >> 25) & 1) rxNew = int32_t(rd((w >> 20) & 7));
        const uint32_t xp = (w >> 23) & 3;
        if (xp == 2) pNew = sext48(int64_t(rx) * int64_t(ry));
        else if (xp == 3) pNew = int64_t(int32_t(rd((w >> 20) & 7)));
        else if (xp == 1) return fail("invalid X-bus operation");
        // Y bus
        int32_t ryNew = ry;
        int64_t acNew = ac;
        if ((w >> 19) & 1) ryNew = int32_t(rd((w >> 14) & 7));
        const uint32_t ya = (w >> 17) & 3;
        if (ya == 1) acNew = 0;
        else if (ya == 2) acNew = aluNew;
        else if (ya == 3) acNew = int64_t(int32_t(rd((w >> 14) & 7)));
        // D1 bus: reads the old accumulator
        const uint32_t d1m = (w >> 12) & 3;
        bool d1w = false;
        uint32_t d1dst = 0, d1val = 0;
        if (d1m == 1) { d1w = true; d1dst = (w >> 8) & 0xF; d1val = uint32_t(sext(w, 8)); }
        else if (d1m == 3) {
            d1w = true; d1dst = (w >> 8) & 0xF;
            uint32_t src = w & 0xF;
            if (src < 8) d1val = rd(src);
            else if (src == 9) d1val = uint32_t(ac);
            else if (src == 10) d1val = uint32_t(int32_t(ac >> 32));
            else return fail("invalid D1 source");
        } else if (d1m == 2) return fail("invalid D1 operation");
        if (d1w && !kD1Dst[d1dst]) return fail("invalid D1 destination");
        // commit
        const uint8_t ctOld[4] = {ct[0], ct[1], ct[2], ct[3]};
        rx = rxNew; ry = ryNew; p = pNew; ac = acNew; alu = aluNew; fz = nfz; fs = nfs; fc = nfc;
        if (d1w) {
            switch (d1dst) {
            case 0: case 1: case 2: case 3: ram[d1dst][ctOld[d1dst] & 63] = d1val; acc.incMask |= uint8_t(1u << d1dst); break;
            case 4: rx = int32_t(d1val); break;
            case 5: p = int64_t(int32_t(d1val)); break;
            case 6: ra0 = d1val; break;
            case 7: wa0 = d1val; break;
            case 10: lop = uint16_t(d1val & 0xFFF); break;
            case 11: top = uint8_t(d1val); break;
            default: break;
            }
        }
        for (int b = 0; b < 4; ++b)
            if (acc.incMask & (1u << b)) ct[b] = uint8_t((ctOld[b] + 1) & 63);
        if (d1w && d1dst >= 12) ct[d1dst - 12] = uint8_t(d1val & 63);
        break;
    }
    case 2: {
        const uint32_t dst = (w >> 26) & 0xF;
        if (!kMviDst[dst]) return fail("invalid MVI destination");
        uint32_t val;
        if (!((w >> 25) & 1)) val = uint32_t(sext(w, 25));
        else {
            if (!cond(w)) break;
            val = uint32_t(sext(w, 19));
        }
        switch (dst) {
        case 0: case 1: case 2: case 3: ram[dst][ct[dst] & 63] = val; ct[dst] = uint8_t((ct[dst] + 1) & 63); break;
        case 4: rx = int32_t(val); break;
        case 5: p = int64_t(int32_t(val)); break;
        case 6: ra0 = val; break;
        case 7: wa0 = val; break;
        case 10: lop = uint16_t(val & 0xFFF); break;
        case 12:
            if (jumpNow) return fail("jump in the delay slot of another jump");
            newJump = true; newTo = uint8_t(val); top = pc;   // TOP = the delay slot, which BTM returns to
            break;
        }
        break;
    }
    default: {
        Insn in = decode(w);
        switch (in.kind) {
        case Kind::Jmp:
            if ((((w >> 25) & 1) == 0) || cond(w)) {
                if (jumpNow) return fail("jump in the delay slot of another jump");
                newJump = true; newTo = uint8_t(w);
            }
            break;
        case Kind::Btm:
            if (lop) {
                if (jumpNow) return fail("BTM in the delay slot of a jump");
                --lop; newJump = true; newTo = top;
            }
            break;
        case Kind::Lps:
            if (lop) {
                --lop;
                lpsBack_ = true;       // the next word runs once, then execution comes back to this LPS
                lpsAt_ = cur;
            }
            break;
        case Kind::End: case Kind::Endi:
            r.endi = in.kind == Kind::Endi;
            r.ok = true;
            return false;
        case Kind::Dma: {
            const bool toD0 = (w >> 12) & 1, hold = (w >> 14) & 1;
            const uint32_t addCode = (w >> 15) & 7;
            const uint32_t bank = (w >> 8) & 7;
            uint32_t count;
            if ((w >> 13) & 1) {
                uint32_t idx = w & 3;
                count = ram[idx][ct[idx] & 63] & 0xFF;
                if ((w >> 2) & 1) ct[idx] = uint8_t((ct[idx] + 1) & 63);
            } else count = w & 0xFF;
            if (!toD0 && bank == 4) return fail("DMA into program RAM is not supported by the simulator");
            if (bank > 3) return fail("invalid DMA RAM");
            if (addCode != 0 && addCode != 2) {
                char b[96];
                std::snprintf(b, sizeof b, "DMA add code %u: the model treats it as %s", addCode, addCode == 1 ? "1 word" : "2^(code-2) words");
                bool seen = false;
                for (auto &s : r.notes) if (s == b) seen = true;
                if (!seen) r.notes.push_back(b);
            }
            const uint32_t step_ = addCode == 0 ? 0 : addCode <= 2 ? 1 : (1u << (addCode - 2));
            uint32_t base = toD0 ? wa0 : ra0;
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t byteAddr = (base + i * step_) << 2;
                if (toD0) {
                    if (!writeWord(byteAddr, ram[bank][ct[bank] & 63]))
                        return fail("DMA write outside the mapped memory (0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%08x", byteAddr); return std::string(b); }() + ")");
                } else {
                    uint32_t v;
                    if (!readWord(byteAddr, v))
                        return fail("DMA read outside the mapped memory (0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%08x", byteAddr); return std::string(b); }() + ")");
                    ram[bank][ct[bank] & 63] = v;
                }
                ct[bank] = uint8_t((ct[bank] + 1) & 63);
            }
            r.dmaWords += count;
            if (!hold) (toD0 ? wa0 : ra0) += count * step_;
            break;
        }
        default:
            return fail("invalid instruction");
        }
        break;
    }
    }
    if (jumpNow) pc = jumpTo;
    if (lpsBack) pc = lpsAt_;
    if (newJump) pending_ = {true, newTo};
    return true;
}

Result Sim::run(uint64_t maxInstructions)
{
    Result r;
    pending_ = {};
    lpsBack_ = false;
    while (r.instructions < maxInstructions) {
        if (!step(r)) {
            if (r.error.empty()) r.ok = true;
            return r;
        }
    }
    r.error = "did not reach END within " + std::to_string(maxInstructions) + " instructions";
    return r;
}

} // namespace srldsp::scu
