#include "scsp.hpp"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "lexer.hpp"

namespace srldsp::scsp {

namespace {

// MPRO bit positions (SCSP manual, same as libavr's DSP_*_SHIFT)
constexpr int B_TRA = 56, B_TWT = 55, B_TWA = 48, B_XSEL = 47, B_YSEL = 45, B_IRA = 38, B_IWT = 37, B_IWA = 32;
constexpr int B_TABLE = 31, B_MWT = 30, B_MRD = 29, B_EWT = 28, B_EWA = 24, B_ADRL = 23, B_FRCL = 22, B_SHIFT = 20;
constexpr int B_YRL = 19, B_NEGB = 18, B_ZERO = 17, B_BSEL = 16, B_COEF = 9, B_MASA = 2, B_ADREB = 1, B_NXADR = 0;

uint64_t bit(bool v, int pos) { return v ? (uint64_t)1 << pos : 0; }
uint64_t num(unsigned v, int pos, unsigned mask) { return (uint64_t)(v & mask) << pos; }
unsigned get(uint64_t w, int pos, unsigned mask) { return (unsigned)(w >> pos) & mask; }
bool getb(uint64_t w, int pos) { return (w >> pos) & 1; }

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

} // namespace

unsigned Options::unusedMask() const
{
    // bits 63, 44 and 7 are never used; the bit that NOFL does not use is free as well
    unsigned lo = 1u << 7;
    lo |= noflBit == 8 ? (1u << 15) : (1u << 8);
    return lo;
}

uint64_t encode(const Fields &f, const Options &o)
{
    return num(f.tra, B_TRA, 0x7F) | bit(f.twt, B_TWT) | num(f.twa, B_TWA, 0x7F) | bit(f.xsel, B_XSEL) |
           num(f.ysel, B_YSEL, 3) | num(f.ira, B_IRA, 0x3F) | bit(f.iwt, B_IWT) | num(f.iwa, B_IWA, 0x1F) |
           bit(f.table, B_TABLE) | bit(f.mwt, B_MWT) | bit(f.mrd, B_MRD) | bit(f.ewt, B_EWT) | num(f.ewa, B_EWA, 0xF) |
           bit(f.adrl, B_ADRL) | bit(f.frcl, B_FRCL) | num(f.shift, B_SHIFT, 3) | bit(f.yrl, B_YRL) |
           bit(f.negb, B_NEGB) | bit(f.zero, B_ZERO) | bit(f.bsel, B_BSEL) | num(f.coef, B_COEF, 0x3F) |
           bit(f.nofl, o.noflBit) | num(f.masa, B_MASA, 0x1F) | bit(f.adreb, B_ADREB) | bit(f.nxadr, B_NXADR);
}

Fields decode(uint64_t w, const Options &o)
{
    Fields f;
    f.tra = get(w, B_TRA, 0x7F); f.twt = getb(w, B_TWT); f.twa = get(w, B_TWA, 0x7F);
    f.xsel = getb(w, B_XSEL); f.ysel = get(w, B_YSEL, 3); f.ira = get(w, B_IRA, 0x3F);
    f.iwt = getb(w, B_IWT); f.iwa = get(w, B_IWA, 0x1F);
    f.table = getb(w, B_TABLE); f.mwt = getb(w, B_MWT); f.mrd = getb(w, B_MRD); f.ewt = getb(w, B_EWT);
    f.ewa = get(w, B_EWA, 0xF); f.adrl = getb(w, B_ADRL); f.frcl = getb(w, B_FRCL); f.shift = get(w, B_SHIFT, 3);
    f.yrl = getb(w, B_YRL); f.negb = getb(w, B_NEGB); f.zero = getb(w, B_ZERO); f.bsel = getb(w, B_BSEL);
    f.coef = get(w, B_COEF, 0x3F); f.nofl = getb(w, o.noflBit); f.masa = get(w, B_MASA, 0x1F);
    f.adreb = getb(w, B_ADREB); f.nxadr = getb(w, B_NXADR);
    return f;
}

// ---------------------------------------------------------------------------------------------------------
// Parser

namespace {

struct Val {
    double v = 0;
    bool isInt = true;
    bool ok = true;
};

class Parser {
public:
    Parser(const std::vector<Token> &t, Diags &d, const Defines &defs, const Options &o, Program &p)
        : t_(t), d_(d), opt_(o), prog_(p)
    {
        for (auto &kv : defs)
            consts_[kv.first] = kv.second;
    }

    bool run();
    // Used to verify that a decoded step text encodes back to the same word.
    bool runStepsOnly(int stepNo);

private:
    const std::vector<Token> &t_;
    Diags &d_;
    Options opt_;
    Program &prog_;
    size_t p_ = 0;
    int next_ = 0;
    std::map<std::string, double> consts_;
    std::map<std::string, int> coefNames_, madrsNames_;
    bool coefUsed_[kCoef] = {}, madrsUsed_[kMadrs] = {};

    const Token &cur() const { return t_[p_]; }
    bool isP(const char *s) const { return cur().kind == Tok::Punct && cur().text == s; }
    bool isId(const char *s) const { return cur().kind == Tok::Ident && cur().text == s; }
    bool eatP(const char *s) { if (isP(s)) { ++p_; return true; } return false; }
    bool eatId(const char *s) { if (isId(s)) { ++p_; return true; } return false; }
    bool failed_ = false;

    struct Abort {};
    [[noreturn]] void fail(Loc l, const std::string &m) { d_.error(l, m); throw Abort{}; }
    void expectP(const char *s)
    {
        if (!eatP(s)) fail(cur().loc, std::string("expected '") + s + "'");
    }
    void expectId(const char *s)
    {
        if (!eatId(s)) fail(cur().loc, std::string("expected '") + s + "'");
    }
    void skipStatement()
    {
        int depth = 0;
        while (cur().kind != Tok::End) {
            if (isP("{")) ++depth;
            if (isP("}")) { if (depth == 0) return; --depth; }
            if (isP(";") && depth == 0) { ++p_; return; }
            ++p_;
        }
    }

    Val primary();
    Val unary();
    Val product();
    Val sum();
    Val expr() { return shiftExpr(); }
    Val shiftExpr();
    int intExpr(const char *what, long long lo, long long hi);
    int index(const char *what, int limit);
    bool toCoef(Val v, Loc l, int16_t &raw);

    void topLevel();
    void declCoef();
    void declMadrs();
    int pickSlot(bool *used, int count, const char *what, Loc l);
    void stepsBlock();
    void stepStatement();

    struct StepState;
    void field(StepState &s);
    int inputRef(Loc l);
    int madrsRef(Loc l);
};

Val Parser::primary()
{
    const Token &k = cur();
    if (k.kind == Tok::Int) { ++p_; return {(double)k.ival, true, true}; }
    if (k.kind == Tok::Real) { ++p_; return {k.rval, false, true}; }
    if (k.kind == Tok::Ident) {
        auto it = consts_.find(k.text);
        if (it != consts_.end()) {
            ++p_;
            return {it->second, it->second == std::floor(it->second), true};
        }
        fail(k.loc, "unknown name '" + k.text + "'");
    }
    if (eatP("(")) {
        Val v = expr();
        expectP(")");
        return v;
    }
    fail(k.loc, "expected a number");
}

Val Parser::unary()
{
    if (eatP("-")) { Val v = unary(); v.v = -v.v; return v; }
    if (eatP("+")) return unary();
    return primary();
}

Val Parser::product()
{
    Val a = unary();
    while (isP("*") || isP("/")) {
        // `acc = in * y` uses '*' too, but expressions never start a field, so this is only reached in numbers
        bool mul = cur().text == "*";
        ++p_;
        Val b = unary();
        a.v = mul ? a.v * b.v : a.v / b.v;
        a.isInt = a.isInt && b.isInt && (mul || a.v == std::floor(a.v));
    }
    return a;
}

Val Parser::sum()
{
    Val a = product();
    while (isP("+") || isP("-")) {
        bool add = cur().text == "+";
        ++p_;
        Val b = product();
        a.v = add ? a.v + b.v : a.v - b.v;
        a.isInt = a.isInt && b.isInt;
    }
    return a;
}

Val Parser::shiftExpr()
{
    Val a = sum();
    while (isP("<<") || isP(">>")) {
        bool left = cur().text == "<<";
        ++p_;
        Val b = sum();
        long long x = (long long)a.v, y = (long long)b.v;
        a.v = (double)(left ? x << y : x >> y);
        a.isInt = true;
    }
    return a;
}

int Parser::intExpr(const char *what, long long lo, long long hi)
{
    Loc l = cur().loc;
    Val v = expr();
    if (!v.isInt || v.v != std::floor(v.v))
        fail(l, std::string(what) + " must be a whole number");
    if (v.v < (double)lo || v.v > (double)hi)
        fail(l, fmt("%s %lld is out of range %lld..%lld", what, (long long)v.v, lo, hi));
    return (int)v.v;
}

int Parser::index(const char *what, int limit)
{
    expectP("[");
    int v = intExpr(what, 0, limit - 1);
    expectP("]");
    return v;
}

// Integers are raw register values; a decimal point means a fraction of full scale (raw = value * 32768).
bool Parser::toCoef(Val v, Loc l, int16_t &raw)
{
    if (v.isInt) {
        if (v.v < -32768 || v.v > 65535) { d_.error(l, "COEF raw value out of 16-bit range"); return false; }
        raw = (int16_t)(uint16_t)(long long)v.v;
        if (raw & 7) d_.warn(l, "COEF low 3 bits are not stored by the hardware");
        return true;
    }
    if (v.v < -1.0 || v.v >= 1.0) {
        d_.error(l, fmt("COEF %g is outside [-1, 1); scale the result with 'shift x2clamp' or split the gain", v.v));
        return false;
    }
    long q = std::lround(v.v * 4096.0);   // 13-bit signed
    if (q > 4095) q = 4095;
    raw = (int16_t)(q * 8);
    if (std::fabs((double)q / 4096.0 - v.v) > 1e-9)
        d_.warn(l, fmt("COEF %g stored as %g (13-bit steps of 1/4096)", v.v, (double)q / 4096.0));
    return true;
}

int Parser::pickSlot(bool *used, int count, const char *what, Loc l)
{
    for (int i = 0; i < count; i++)
        if (!used[i]) return i;
    fail(l, std::string("no free ") + what + " slot");
}

void Parser::declCoef()
{
    // coef[n] = value;   coef NAME [@ n] = value;
    Loc l = cur().loc;
    int slot = -1;
    std::string name;
    if (isP("[")) {
        slot = index("COEF index", kCoef);
    } else {
        if (cur().kind != Tok::Ident) fail(cur().loc, "expected a name or '['");
        name = cur().text;
        ++p_;
        if (eatP("@")) slot = intExpr("COEF index", 0, kCoef - 1);
    }
    expectP("=");
    Loc vl = cur().loc;
    Val v = expr();
    expectP(";");
    if (slot < 0) slot = pickSlot(coefUsed_, kCoef, "COEF", l);
    if (coefUsed_[slot]) fail(l, fmt("COEF %d is already set", slot));
    coefUsed_[slot] = true;
    if (!name.empty()) coefNames_[name] = slot;
    int16_t raw = 0;
    if (toCoef(v, vl, raw)) prog_.coef[slot] = raw;
}

void Parser::declMadrs()
{
    Loc l = cur().loc;
    int slot = -1;
    std::string name;
    if (isP("[")) {
        slot = index("MADRS index", kMadrs);
    } else {
        if (cur().kind != Tok::Ident) fail(cur().loc, "expected a name or '['");
        name = cur().text;
        ++p_;
        if (eatP("@")) slot = intExpr("MADRS index", 0, kMadrs - 1);
    }
    expectP("=");
    int v = intExpr("MADRS value", 0, 0xFFFF);
    expectP(";");
    if (slot < 0) slot = pickSlot(madrsUsed_, kMadrs, "MADRS", l);
    if (madrsUsed_[slot]) fail(l, fmt("MADRS %d is already set", slot));
    madrsUsed_[slot] = true;
    if (!name.empty()) madrsNames_[name] = slot;
    prog_.madrs[slot] = (uint16_t)v;
}

void Parser::topLevel()
{
    const Token &k = cur();
    if (k.kind != Tok::Ident) fail(k.loc, "expected a declaration");
    const std::string w = k.text;
    ++p_;
    if (w == "target") {
        Loc l = cur().loc;
        if (cur().kind != Tok::Ident) fail(l, "expected a target name");
        if (cur().text != "scsp") fail(l, "this file says target '" + cur().text + "', srldspc reads .sdsp files as scsp");
        ++p_;
        expectP(";");
    } else if (w == "name") {
        Loc l = cur().loc;
        if (cur().kind != Tok::String) fail(l, "expected a string");
        if (cur().text.size() > 32) fail(l, "EXB name is longer than 32 bytes");
        prog_.name = cur().text;
        ++p_;
        expectP(";");
    } else if (w == "ring") {
        Loc l = cur().loc;
        Val v = expr();
        if (cur().kind == Tok::Ident && (cur().text == "k" || cur().text == "K")) { ++p_; v.v *= 1024; }
        expectP(";");
        long long words = (long long)v.v;
        int code = -1;
        for (int c = 0; c < 4; c++)
            if (words == (8192LL << c)) code = c;
        if (code < 0) fail(l, "ring size must be 8k, 16k, 32k or 64k words");
        prog_.rbl = code;
        prog_.ringSet = true;
    } else if (w == "const") {
        if (cur().kind != Tok::Ident) fail(cur().loc, "expected a name");
        std::string n = cur().text;
        ++p_;
        expectP("=");
        Val v = expr();
        expectP(";");
        consts_[n] = v.v;
    } else if (w == "coef") {
        declCoef();
    } else if (w == "madrs") {
        declMadrs();
    } else if (w == "hdr") {
        Loc l = cur().loc;
        int n = index("header byte", kExbHeader);
        if (n <= 32) fail(l, "header bytes 0..32 are set with name and ring");
        expectP("=");
        int v = intExpr("header value", 0, 255);
        expectP(";");
        prog_.hdrExtra[n] = (uint8_t)v;
    } else if (w == "steps") {
        stepsBlock();
    } else {
        fail(k.loc, "unknown declaration '" + w + "'");
    }
}

bool Parser::run()
{
    while (cur().kind != Tok::End) {
        size_t before = p_;
        try {
            topLevel();
        } catch (Abort &) {
            if (p_ == before) ++p_;
            skipStatement();
        }
    }
    return d_.errors() == 0;
}

bool Parser::runStepsOnly(int stepNo)
{
    next_ = stepNo;
    try {
        while (cur().kind != Tok::End) stepStatement();
    } catch (Abort &) {
        return false;
    }
    return d_.errors() == 0;
}

void Parser::stepsBlock()
{
    expectP("{");
    while (!isP("}")) {
        if (cur().kind == Tok::End) fail(cur().loc, "missing '}' for steps block");
        size_t before = p_;
        try {
            stepStatement();
        } catch (Abort &) {
            if (p_ == before) ++p_;
            skipStatement();
        }
    }
    expectP("}");
}

struct Parser::StepState {
    Fields f;
    bool raw = false;
    uint64_t rawWord = 0;
    int stepNo = 0;
    Loc loc;
    // one slot per field kind, to catch "set twice"
    std::map<std::string, Loc> seen;
    int traVal = -1;
    Loc traLoc;
    char adrsFrom = 0;   // 'i' or 'o'
    Loc adrsLoc;
    int fieldCount = 0;
};

int Parser::inputRef(Loc l)
{
    if (cur().kind != Tok::Ident) fail(l, "expected mems[n], mixs[n] or exts[n]");
    std::string w = cur().text;
    ++p_;
    if (w == "mems") return index("MEMS index", kMems);
    if (w == "mixs") return 0x20 + index("MIXS index", 16);
    if (w == "exts") return 0x30 + index("EXTS index", 2);
    fail(l, "expected mems[n], mixs[n] or exts[n]");
}

int Parser::madrsRef(Loc l)
{
    if (cur().kind != Tok::Ident) fail(l, "expected madrs[n] or a MADRS name");
    std::string w = cur().text;
    ++p_;
    if (w == "madrs") return index("MADRS index", kMadrs);
    auto it = madrsNames_.find(w);
    if (it == madrsNames_.end()) fail(l, "unknown MADRS name '" + w + "'");
    return it->second;
}

void Parser::field(StepState &s)
{
    Loc l = cur().loc;
    if (cur().kind != Tok::Ident) fail(l, "expected a field");
    std::string w = cur().text;
    ++p_;
    auto once = [&](const char *kind) {
        auto it = s.seen.find(kind);
        if (it != s.seen.end())
            fail(l, fmt("%s is set twice in step %d (first at column %d)", kind, s.stepNo, it->second.col));
        s.seen[kind] = l;
    };
    auto setTra = [&](int v, Loc at) {
        if (s.traVal >= 0 && s.traVal != v)
            fail(at, fmt("TRA: temp[%d] and temp[%d] in one step (X and B share the TEMP read address); first at column %d",
                         s.traVal, v, s.traLoc.col));
        s.traVal = v;
        s.traLoc = at;
        s.f.tra = (unsigned)v;
    };
    Fields &f = s.f;

    if (w == "raw") {
        s.raw = true;
        int64_t v = 0;
        Loc vl = cur().loc;
        if (cur().kind != Tok::Int) fail(vl, "expected a 64-bit hex word");
        v = (int64_t)std::strtoull(cur().text.c_str(), nullptr, 0);
        ++p_;
        s.rawWord = (uint64_t)v;
        return;
    }
    if (w == "in") {
        once("in");
        expectP("=");
        f.ira = (unsigned)inputRef(l);
    } else if (w == "acc") {
        once("acc");
        expectP("=");
        // X
        Loc xl = cur().loc;
        if (eatId("in")) {
            f.xsel = true;
        } else if (eatId("temp")) {
            f.xsel = false;
            setTra(index("TEMP index", kTemp), xl);
        } else {
            fail(xl, "X must be 'in' or temp[n]");
        }
        expectP("*");
        // Y
        Loc yl = cur().loc;
        if (eatId("frc")) {
            f.ysel = 0;
        } else if (eatId("yhi")) {
            f.ysel = 2;
        } else if (eatId("ylo")) {
            f.ysel = 3;
        } else if (eatId("coef")) {
            f.ysel = 1;
            f.coef = (unsigned)index("COEF index", kCoef);
        } else if (cur().kind == Tok::Ident && coefNames_.count(cur().text)) {
            f.ysel = 1;
            f.coef = (unsigned)coefNames_[cur().text];
            ++p_;
        } else {
            fail(yl, "Y must be frc, coef[n], a COEF name, yhi or ylo");
        }
        // B
        if (isP("+") || isP("-")) {
            bool neg = cur().text == "-";
            ++p_;
            Loc bl = cur().loc;
            if (eatId("acc")) {
                f.bsel = true;
                f.zero = false;
            } else if (eatId("temp")) {
                f.bsel = false;
                f.zero = false;
                setTra(index("TEMP index", kTemp), bl);
            } else if (cur().kind == Tok::Int && cur().ival == 0) {
                ++p_;
                if (neg) fail(bl, "'- 0' is not a valid B operand");
                f.zero = true;
            } else {
                fail(bl, "B must be acc, temp[n] or 0");
            }
            f.negb = neg;
        } else {
            f.zero = true;
        }
    } else if (w == "y") {
        once("y");
        expectP("=");
        expectId("in");
        f.yrl = true;
    } else if (w == "temp") {
        once("temp");
        int n = index("TEMP index", kTemp);
        expectP("=");
        expectId("out");
        f.twt = true;
        f.twa = (unsigned)n;
    } else if (w == "efreg") {
        once("efreg");
        int n = index("EFREG index", kEfreg);
        expectP("+=");
        expectId("out");
        f.ewt = true;
        f.ewa = (unsigned)n;
    } else if (w == "frc") {
        once("frc");
        expectP("=");
        expectId("out");
        f.frcl = true;
    } else if (w == "adrs") {
        once("adrs");
        expectP("=");
        f.adrl = true;
        if (eatId("in")) s.adrsFrom = 'i';
        else if (eatId("out")) s.adrsFrom = 'o';
        else fail(cur().loc, "expected 'in' or 'out'");
        s.adrsLoc = l;
    } else if (w == "mrd" || w == "mwt") {
        once("memory operation");
        if (w == "mrd") f.mrd = true; else f.mwt = true;
        if (!(s.stepNo & 1))
            fail(l, fmt("%s on even step %d: memory operations run only on odd steps", w.c_str(), s.stepNo));
        f.masa = (unsigned)madrsRef(cur().loc);
        for (;;) {
            if (eatId("table")) f.table = true;
            else if (eatId("nofl")) f.nofl = true;
            else if (eatId("adreb")) f.adreb = true;
            else if (eatId("nxadr")) f.nxadr = true;
            else if (isP("+") && t_[p_ + 1].kind == Tok::Ident && t_[p_ + 1].text == "adrs") { p_ += 2; f.adreb = true; }
            else if (isP("+") && t_[p_ + 1].kind == Tok::Int && t_[p_ + 1].ival == 1) { p_ += 2; f.nxadr = true; }
            else break;
        }
    } else if (w == "mems") {
        once("mems write");
        int n = index("MEMS index", kMems);
        expectP("=");
        expectId("mem");
        f.iwt = true;
        f.iwa = (unsigned)n;
    } else if (w == "shift") {
        once("shift");
        Loc sl = cur().loc;
        if (cur().kind != Tok::Ident) fail(sl, "expected clamp, x2clamp, x2wrap or wrap");
        std::string m = cur().text;
        ++p_;
        if (m == "clamp") f.shift = 0;
        else if (m == "x2clamp" || m == "x2") f.shift = 1;
        else if (m == "x2wrap") f.shift = 2;
        else if (m == "wrap") f.shift = 3;
        else fail(sl, "unknown shift mode '" + m + "'");
    } else {
        fail(l, "unknown field '" + w + "'");
    }
    ++s.fieldCount;
}

void Parser::stepStatement()
{
    Loc l = cur().loc;
    if (cur().kind != Tok::Ident) fail(l, "expected step, nop or align");
    std::string w = cur().text;
    ++p_;
    if (w == "nop") {
        int n = 1;
        if (!isP(";")) n = intExpr("nop count", 1, kSteps);
        expectP(";");
        next_ += n;
        return;
    }
    if (w == "align") {
        expectId("odd");
        expectP(";");
        if (!(next_ & 1)) ++next_;
        return;
    }
    if (w != "step") fail(l, "expected step, nop or align");

    StepState s;
    s.loc = l;
    if (eatP("@")) next_ = intExpr("step number", 0, kSteps - 1);
    if (next_ >= kSteps) fail(l, fmt("step %d is beyond the 128 steps of the DSP", next_));
    s.stepNo = next_;
    if (prog_.used[s.stepNo])
        fail(l, fmt("step %d is already written (line %d)", s.stepNo, prog_.loc[s.stepNo].line));

    for (;;) {
        field(s);
        if (eatP(",")) continue;
        expectP(";");
        break;
    }
    if (s.raw && s.fieldCount) fail(l, "raw must be the only field of a step");
    if (!s.raw) {
        if (s.adrsFrom == 'o' && s.f.shift != 3)
            fail(s.adrsLoc, "adrs = out needs 'shift wrap' (the address comes from the shifter only in wrap mode)");
        if (s.adrsFrom == 'i' && s.f.shift == 3)
            fail(s.adrsLoc, "adrs = in cannot use 'shift wrap' (wrap makes ADRS come from the shifter: write adrs = out)");
    }
    prog_.word[s.stepNo] = s.raw ? s.rawWord : encode(s.f, opt_);
    prog_.raw[s.stepNo] = s.raw;
    prog_.used[s.stepNo] = true;
    prog_.loc[s.stepNo] = l;
    next_ = s.stepNo + 1;
}

} // namespace

bool parse(const std::string &src, const Defines &defs, const Options &opt, Diags &diags, Program &out)
{
    std::vector<Token> toks = lex(src, diags);
    if (diags.errors()) return false;
    Parser p(toks, diags, defs, opt, out);
    return p.run();
}

// ---------------------------------------------------------------------------------------------------------
// Text of one step

static std::string inputName(unsigned ira)
{
    if (ira < 0x20) return fmt("mems[%u]", ira);
    if (ira < 0x30) return fmt("mixs[%u]", ira - 0x20);
    return fmt("exts[%u]", ira - 0x30);
}

static bool fieldText(uint64_t w, const Options &o, std::string &out)
{
    Fields f = decode(w, o);
    std::vector<std::string> parts;

    if (f.ira > 0x31) return false;
    bool usesIn = f.xsel || f.yrl || (f.adrl && f.shift != 3);
    if (f.ira != 0 || usesIn) parts.push_back("in = " + inputName(f.ira));

    bool accDefault = !f.xsel && f.ysel == 0 && !f.bsel && !f.zero && !f.negb && f.tra == 0;
    bool traUsed = !f.xsel || (!f.bsel && !f.zero);
    if (!accDefault) {
        std::string a = "acc = ";
        a += f.xsel ? "in" : fmt("temp[%u]", f.tra);
        a += " * ";
        switch (f.ysel) {
        case 0: a += "frc"; break;
        case 1: a += fmt("coef[%u]", f.coef); break;
        case 2: a += "yhi"; break;
        default: a += "ylo"; break;
        }
        if (f.zero) {
            if (f.negb || f.bsel) return false;
        } else {
            a += f.negb ? " - " : " + ";
            a += f.bsel ? "acc" : fmt("temp[%u]", f.tra);
        }
        parts.push_back(a);
        if (!traUsed && f.tra) return false;
    }
    if (f.yrl) parts.push_back("y = in");
    if (f.twt) parts.push_back(fmt("temp[%u] = out", f.twa)); else if (f.twa) return false;
    if (f.ewt) parts.push_back(fmt("efreg[%u] += out", f.ewa)); else if (f.ewa) return false;
    if (f.frcl) parts.push_back("frc = out");
    if (f.adrl) parts.push_back(f.shift == 3 ? "adrs = out" : "adrs = in");
    if (f.mrd || f.mwt) {
        if (f.mrd && f.mwt) return false;
        std::string m = f.mrd ? "mrd" : "mwt";
        m += fmt(" madrs[%u]", f.masa);
        if (f.table) m += " table";
        if (f.nofl) m += " nofl";
        if (f.adreb) m += " adreb";
        if (f.nxadr) m += " nxadr";
        parts.push_back(m);
    } else if (f.masa || f.table || f.nofl || f.adreb || f.nxadr) {
        return false;
    }
    if (f.iwt) parts.push_back(fmt("mems[%u] = mem", f.iwa)); else if (f.iwa) return false;
    if (f.coef && f.ysel != 1) return false;
    if (f.shift) {
        static const char *names[] = {"clamp", "x2clamp", "x2wrap", "wrap"};
        parts.push_back(std::string("shift ") + names[f.shift]);
    }
    if (parts.empty()) return false;
    out.clear();
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out += ", ";
        out += parts[i];
    }
    return true;
}

std::string stepText(uint64_t word, int stepNo, const Options &opt, bool *wasRaw)
{
    if (wasRaw) *wasRaw = false;
    std::string text;
    uint64_t unused = ((uint64_t)1 << 63) | ((uint64_t)1 << 44) | opt.unusedMask();
    if (!(word & unused) && fieldText(word, opt, text)) {
        // prove it: parse the text back and compare
        Diags d("<verify>");
        std::vector<Token> toks = lex(fmt("step @%d %s;", stepNo, text.c_str()), d);
        Program tmp;
        Parser p(toks, d, {}, opt, tmp);
        if (p.runStepsOnly(stepNo) && tmp.word[stepNo] == word)
            return text;
    }
    if (wasRaw) *wasRaw = true;
    return fmt("raw 0x%016llX", (unsigned long long)word);
}

std::string coefComment(int16_t raw)
{
    return fmt("%.4f", raw / 32768.0);
}

// ---------------------------------------------------------------------------------------------------------
// Checks

void check(const Program &p, const Options &opt, Diags &d)
{
    int lastMrd = -1;
    bool memOps = false, tableless = false;
    for (int i = 0; i < kSteps; i++) {
        if (!p.used[i]) continue;
        Loc l = p.loc[i];
        Fields f = decode(p.word[i], opt);
        uint64_t unused = ((uint64_t)1 << 63) | ((uint64_t)1 << 44) | opt.unusedMask();
        if (p.word[i] & unused)
            d.warn(l, fmt("step %d sets bits that no field uses (0x%016llX)", i, (unsigned long long)(p.word[i] & unused)));
        if (f.ira > 0x31)
            d.error(l, fmt("step %d: IRA 0x%02X is not a valid input", i, f.ira));
        if ((f.mrd || f.mwt) && !(i & 1))
            d.warn(l, fmt("step %d: memory operation on an even step does nothing", i));
        if (f.mrd && f.mwt)
            d.error(l, fmt("step %d: MRD and MWT in one step", i));
        if (f.mrd || f.mwt) {
            memOps = true;
            if (!f.table) tableless = true;
        }
        if (f.iwt) {
            if (lastMrd < 0)
                d.warn(l, fmt("step %d: IWT with no earlier MRD in this program (it stores a value left over from the previous sample)", i));
            else if (i - lastMrd < 2)
                d.warn(l, fmt("step %d: IWT is %d step after the MRD at step %d; the manual needs 2", i, i - lastMrd, lastMrd));
        }
        if (f.mrd) lastMrd = i;
    }
    if (memOps && tableless && !p.ringSet)
        d.warn({1, 1}, "memory operations use the ring (TABLE = 0) but no 'ring' size is declared; the ring is 8k words");
}

// ---------------------------------------------------------------------------------------------------------
// Output

static std::string escapeName(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 0x20 || c > 0x7E) o += fmt("\\x%02X", c);
        else o += (char)c;
    }
    return o + "\"";
}

std::string disassemble(const Program &p, const Options &opt, const std::string &comment, int *rawSteps)
{
    std::string o;
    if (!comment.empty()) o += "// " + comment + "\n";
    o += "target scsp;\n";
    if (!p.name.empty()) o += "name " + escapeName(p.name) + ";\n";
    if (p.rbl) o += fmt("ring %dk;\n", 8 << p.rbl);
    for (int i = 33; i < kExbHeader; i++)
        if (p.hdrExtra[i]) o += fmt("hdr[%d] = %u;\n", i, p.hdrExtra[i]);
    o += "\n";
    for (int i = 0; i < kCoef; i++)
        if (p.coef[i]) o += fmt("coef[%d] = 0x%04X;   // %s\n", i, (unsigned)(uint16_t)p.coef[i], coefComment(p.coef[i]).c_str());
    for (int i = 0; i < kMadrs; i++)
        if (p.madrs[i]) o += fmt("madrs[%d] = 0x%04X;\n", i, p.madrs[i]);
    o += "\nsteps {\n";
    int raws = 0;
    for (int i = 0; i < kSteps; i++) {
        if (!p.word[i]) continue;
        bool wasRaw = false;
        std::string t = stepText(p.word[i], i, opt, &wasRaw);
        if (wasRaw) ++raws;
        o += fmt("    step @%d %s;\n", i, t.c_str());
    }
    o += "}\n";
    if (rawSteps) *rawSteps = raws;
    return o;
}

std::string listing(const Program &p, const Options &opt)
{
    std::string o;
    o += fmt("; %s  ring %dk words  NOFL bit %d\n", p.name.empty() ? "(unnamed)" : p.name.c_str(), 8 << p.rbl, opt.noflBit);
    int last = -1;
    for (int i = 0; i < kSteps; i++)
        if (p.word[i]) last = i;
    o += fmt("; %d steps used of %d\n", last + 1, kSteps);
    for (int i = 0; i < kSteps; i++) {
        if (!p.word[i]) continue;
        std::string t = stepText(p.word[i], i, opt);
        std::string src = p.used[i] && p.loc[i].line ? fmt("  ; line %d", p.loc[i].line) : "";
        o += fmt("%3d  %016llX  %s%s\n", i, (unsigned long long)p.word[i], t.c_str(), src.c_str());
    }
    return o;
}

std::vector<uint8_t> toExb(const Program &p)
{
    std::vector<uint8_t> b(kExbBytes, 0);
    for (size_t i = 0; i < p.name.size() && i < 32; i++) b[i] = (uint8_t)p.name[i];
    b[32] = (uint8_t)p.rbl;
    for (int i = 33; i < kExbHeader; i++) b[(size_t)i] = p.hdrExtra[i];
    for (int i = 0; i < kCoef; i++) {
        b[(size_t)(64 + i * 2)] = (uint8_t)((uint16_t)p.coef[i] >> 8);
        b[(size_t)(65 + i * 2)] = (uint8_t)p.coef[i];
    }
    for (int i = 0; i < kMadrs; i++) {
        b[(size_t)(192 + i * 2)] = (uint8_t)(p.madrs[i] >> 8);
        b[(size_t)(193 + i * 2)] = (uint8_t)p.madrs[i];
    }
    for (int i = 0; i < kSteps; i++)
        for (int k = 0; k < 8; k++)
            b[(size_t)(320 + i * 8 + k)] = (uint8_t)(p.word[i] >> (56 - 8 * k));
    return b;
}

bool fromExb(const uint8_t *d, size_t size, Program &p, std::string &err)
{
    if (size != (size_t)kExbBytes) { err = fmt("an EXB image is %d bytes, this file is %zu", kExbBytes, size); return false; }
    p = Program();
    size_t n = 32;
    while (n && d[n - 1] == 0) --n;
    p.name.assign((const char *)d, n);
    if (d[32] > 3) { err = "EXB ring byte (offset 32) is above 3"; return false; }
    p.rbl = d[32];
    p.ringSet = p.rbl != 0;
    for (int i = 33; i < kExbHeader; i++) p.hdrExtra[i] = d[i];
    for (int i = 0; i < kCoef; i++) p.coef[i] = (int16_t)((d[64 + i * 2] << 8) | d[65 + i * 2]);
    for (int i = 0; i < kMadrs; i++) p.madrs[i] = (uint16_t)((d[192 + i * 2] << 8) | d[193 + i * 2]);
    for (int i = 0; i < kSteps; i++) {
        uint64_t w = 0;
        for (int k = 0; k < 8; k++) w = (w << 8) | d[320 + i * 8 + k];
        p.word[i] = w;
        p.used[i] = w != 0;
    }
    return true;
}

} // namespace srldsp::scsp
