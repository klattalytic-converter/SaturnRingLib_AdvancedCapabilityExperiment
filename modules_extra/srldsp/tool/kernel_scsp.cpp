#include "kernel_scsp.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include "lexer.hpp"

namespace srldsp::scsp {

namespace {

constexpr int kCounterSteps = 10;     // avr's counter preamble (avr_geo2.h)
constexpr int kMaxLaneSteps = 64;
constexpr int kMaxLanes = 16;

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

struct CoefRef {
    bool literal = false;
    double value = 0;       // literal
    int uniform = -1;       // index into Kernel::uniforms
    int element = 0;
    Loc loc;
};

struct Term {
    int in = -1;            // input element, -1 for the constant word
    CoefRef ref;
};

struct Chain {
    std::vector<Term> terms;
    unsigned shift = 0;
    bool set = false;
};

class KParser {
public:
    KParser(const std::vector<Token> &t, Diags &d, const Defines &defs, const Options &o, Kernel &k)
        : t_(t), d_(d), opt_(o), k_(k)
    {
        for (auto &kv : defs) consts_[kv.first] = kv.second;
    }

    bool run()
    {
        try {
            if (eatId("target")) {
                if (!eatId("scsp")) fail(cur().loc, "kernels in .sdsp files are for target scsp");
                expectP(";");
            }
            while (isId("const")) {
                ++p_;
                std::string n = ident("a name");
                expectP("=");
                consts_[n] = cexpr();
                expectP(";");
            }
            if (!eatId("kernel")) fail(cur().loc, "expected 'kernel'");
            k_.name = ident("a kernel name");
            params();
            expectP("{");
            while (!isP("}")) {
                if (cur().kind == Tok::End) fail(cur().loc, "missing '}'");
                statement();
            }
            ++p_;
            if (cur().kind != Tok::End) fail(cur().loc, "one kernel per file");
            finish();
        } catch (Abort &) {
        }
        return d_.errors() == 0;
    }

private:
    const std::vector<Token> &t_;
    Diags &d_;
    Options opt_;
    Kernel &k_;
    size_t p_ = 0;
    std::map<std::string, double> consts_, vars_;
    std::vector<Chain> chains_;
    int iterations_ = 0;
    int sharedUniforms_ = 0;     // shared uniform elements; the literals follow them in the shared area

    struct Abort {};
    [[noreturn]] void fail(Loc l, const std::string &m) { d_.error(l, m); throw Abort{}; }
    const Token &cur() const { return t_[p_]; }
    bool isP(const char *s) const { return cur().kind == Tok::Punct && cur().text == s; }
    bool isId(const char *s) const { return cur().kind == Tok::Ident && cur().text == s; }
    bool eatP(const char *s) { if (isP(s)) { ++p_; return true; } return false; }
    bool eatId(const char *s) { if (isId(s)) { ++p_; return true; } return false; }
    void expectP(const char *s) { if (!eatP(s)) fail(cur().loc, std::string("expected '") + s + "'"); }
    std::string ident(const char *what)
    {
        if (cur().kind != Tok::Ident) fail(cur().loc, std::string("expected ") + what);
        return t_[p_++].text;
    }
    int uniformIndex(const std::string &n) const
    {
        for (size_t i = 0; i < k_.uniforms.size(); i++) if (k_.uniforms[i].name == n) return (int)i;
        return -1;
    }
    static int findArray(const std::vector<KernelArray> &a, const std::string &n)
    {
        for (size_t i = 0; i < a.size(); i++) if (a[i].name == n) return (int)i;
        return -1;
    }
    bool nameTaken(const std::string &n) const
    {
        return uniformIndex(n) >= 0 || findArray(k_.ins, n) >= 0 || findArray(k_.outs, n) >= 0;
    }

    // constant expressions: loop bounds, indexes, consts
    double cexpr()
    {
        double a = cterm();
        while (isP("+") || isP("-")) {
            bool add = cur().text == "+";
            ++p_;
            double b = cterm();
            a = add ? a + b : a - b;
        }
        return a;
    }
    double cterm()
    {
        double a = cunary();
        while (isP("*") || isP("/")) {
            bool mul = cur().text == "*";
            ++p_;
            double b = cunary();
            a = mul ? a * b : a / b;
        }
        return a;
    }
    double cunary()
    {
        if (eatP("-")) return -cunary();
        return cprimary();
    }
    double cprimary()
    {
        const Token &k = cur();
        if (k.kind == Tok::Int) { ++p_; return (double)k.ival; }
        if (k.kind == Tok::Real) { ++p_; return k.rval; }
        if (k.kind == Tok::Ident) {
            auto v = vars_.find(k.text);
            if (v != vars_.end()) { ++p_; return v->second; }
            auto c = consts_.find(k.text);
            if (c != consts_.end()) { ++p_; return c->second; }
            fail(k.loc, "unknown name '" + k.text + "'");
        }
        if (eatP("(")) { double v = cexpr(); expectP(")"); return v; }
        fail(k.loc, "expected a number");
    }
    int cint(const char *what, long long lo, long long hi)
    {
        Loc l = cur().loc;
        double v = cexpr();
        if (v != std::floor(v)) fail(l, std::string(what) + " must be a whole number");
        if (v < (double)lo || v > (double)hi) fail(l, fmt("%s %lld is out of range %lld..%lld", what, (long long)v, lo, hi));
        return (int)v;
    }

    void params();
    void statement();
    void forLoop();
    void assignment();
    void skipBlock();
    void sumOfTerms(Chain &c);
    void finish();
    int toRaw(double v, Loc l);
    void schedule();
};

void KParser::params()
{
    expectP("(");
    if (!isP(")")) {
        for (;;) {
            Loc l = cur().loc;
            bool shared = eatId("shared");
            if (eatId("uniform")) {
                KernelUniform u;
                u.name = ident("a uniform name");
                u.shared = shared;
                expectP(":");
                if (!eatId("coef")) fail(cur().loc, "a uniform has type coef");
                while (isP("[")) {
                    ++p_;
                    int d = cint("array size", 1, 64);
                    expectP("]");
                    u.dims.push_back(d);
                    u.count *= d;
                }
                if (nameTaken(u.name)) fail(l, "'" + u.name + "' is declared twice");
                k_.uniforms.push_back(u);
            } else {
                if (shared) fail(l, "only a uniform can be shared");
                bool isIn = isId("in");
                if (!isIn && !isId("out")) fail(cur().loc, "expected in, out or uniform");
                ++p_;
                KernelArray a;
                a.name = ident("a name");
                expectP(":");
                Loc tl = cur().loc;
                std::string ty = ident("a type");
                if (ty == "f16") fail(tl, "f16 elements are not supported yet; use i16");
                if (ty != "i16") fail(tl, "element type must be i16");
                if (isP("[")) {
                    ++p_;
                    a.count = cint("array size", 1, 31);
                    a.scalar = false;
                    expectP("]");
                }
                if (nameTaken(a.name)) fail(l, "'" + a.name + "' is declared twice");
                a.first = isIn ? k_.nIn : k_.nOut;
                (isIn ? k_.nIn : k_.nOut) += a.count;
                (isIn ? k_.ins : k_.outs).push_back(a);
            }
            if (!eatP(",")) break;
        }
    }
    expectP(")");
    if (!k_.nIn) fail(cur().loc, "a kernel needs at least one in array");
    if (!k_.nOut) fail(cur().loc, "a kernel needs at least one out array");
    chains_.resize((size_t)k_.nOut);
}

void KParser::skipBlock()
{
    int depth = 1;
    while (cur().kind != Tok::End) {
        if (isP("{")) ++depth;
        else if (isP("}") && --depth == 0) return;
        ++p_;
    }
    fail(cur().loc, "missing '}'");
}

void KParser::statement()
{
    if (isId("const")) {
        ++p_;
        std::string n = ident("a name");
        expectP("=");
        consts_[n] = cexpr();
        expectP(";");
    } else if (isId("for")) {
        ++p_;
        forLoop();
    } else {
        assignment();
    }
}

void KParser::forLoop()
{
    std::string var = ident("a loop variable");
    if (!eatId("in")) fail(cur().loc, "expected 'in'");
    int lo = cint("loop start", -1000, 100000);
    expectP("..");
    int hi = cint("loop end", -1000, 100000);
    expectP("{");
    size_t bodyStart = p_;
    skipBlock();
    size_t bodyEnd = p_;       // the closing brace
    auto saved = vars_.find(var);
    bool had = saved != vars_.end();
    double old = had ? saved->second : 0;
    for (int i = lo; i < hi; i++) {
        if (++iterations_ > 4096) fail(t_[bodyStart].loc, "loops unroll to more than 4096 iterations");
        vars_[var] = i;
        p_ = bodyStart;
        while (p_ < bodyEnd) statement();
    }
    if (had) vars_[var] = old; else vars_.erase(var);
    p_ = bodyEnd + 1;
}

void KParser::assignment()
{
    Loc l = cur().loc;
    std::string name = ident("an output name");
    int a = findArray(k_.outs, name);
    if (a < 0) {
        if (findArray(k_.ins, name) >= 0) fail(l, "'" + name + "' is an input and cannot be written");
        fail(l, "unknown output '" + name + "'");
    }
    const KernelArray &A = k_.outs[(size_t)a];
    int idx = 0;
    if (!A.scalar) {
        expectP("[");
        idx = cint("index", 0, A.count - 1);
        expectP("]");
    }
    expectP("=");
    Chain &c = chains_[(size_t)(A.first + idx)];
    if (c.set) fail(l, fmt("%s[%d] is assigned twice", name.c_str(), idx));
    c.set = true;
    sumOfTerms(c);
    if (eatId("shift")) {
        Loc sl = cur().loc;
        std::string m = ident("a shift mode");
        if (m == "clamp") c.shift = 0;
        else if (m == "x2clamp" || m == "x2") c.shift = 1;
        else if (m == "x2wrap") c.shift = 2;
        else if (m == "wrap") c.shift = 3;
        else fail(sl, "unknown shift mode '" + m + "'");
    }
    expectP(";");
}

// One factor of a term: a number, a uniform element, or an input element.
void KParser::sumOfTerms(Chain &c)
{
    struct Factor {
        bool isCoef = false, isInput = false;
        CoefRef coef;
        int input = 0;
        Loc loc;
    };
    auto factor = [&]() -> Factor {
        Factor f;
        f.loc = cur().loc;
        bool neg = eatP("-");
        if (cur().kind == Tok::Int || cur().kind == Tok::Real || isP("(") ||
            (cur().kind == Tok::Ident && (vars_.count(cur().text) || consts_.count(cur().text)))) {
            double v = cprimary();
            f.isCoef = true;
            f.coef.literal = true;
            f.coef.value = neg ? -v : v;
            f.coef.loc = f.loc;
            return f;
        }
        if (cur().kind != Tok::Ident) fail(f.loc, "expected a coefficient or an input");
        std::string name = t_[p_++].text;
        int u = uniformIndex(name);
        if (u >= 0) {
            const KernelUniform &U = k_.uniforms[(size_t)u];
            int elem = 0;
            for (size_t d = 0; d < U.dims.size(); d++) {
                if (!isP("[")) fail(f.loc, "'" + name + "' is an array: index every dimension");
                ++p_;
                int i = cint("index", 0, U.dims[d] - 1);
                expectP("]");
                elem = elem * U.dims[d] + i;
            }
            if (neg) fail(f.loc, "a uniform cannot be negated here: pass the negative value in the uniform");
            f.isCoef = true;
            f.coef.uniform = u;
            f.coef.element = elem;
            f.coef.loc = f.loc;
            return f;
        }
        int in = findArray(k_.ins, name);
        if (in >= 0) {
            const KernelArray &A = k_.ins[(size_t)in];
            int idx = 0;
            if (!A.scalar) { expectP("["); idx = cint("index", 0, A.count - 1); expectP("]"); }
            if (neg) fail(f.loc, "negate the coefficient, not the input: write -0.5 * x");
            f.isInput = true;
            f.input = A.first + idx;
            return f;
        }
        if (findArray(k_.outs, name) >= 0) fail(f.loc, "'" + name + "' is an output and cannot be read");
        fail(f.loc, "unknown name '" + name + "'");
    };

    bool negate = false;
    for (;;) {
        Loc tl = cur().loc;
        Factor a = factor();
        Factor b;
        bool two = false;
        if (eatP("*")) { b = factor(); two = true; }
        Factor *coef = nullptr, *in = nullptr;
        if (two) {
            if (a.isCoef && b.isInput) { coef = &a; in = &b; }
            else if (a.isInput && b.isCoef) { coef = &b; in = &a; }
            else if (a.isInput && b.isInput) fail(tl, "two inputs cannot be multiplied: each term is one coefficient times one input");
            else fail(tl, "each term is one coefficient times one input");
        } else if (a.isCoef && !a.coef.literal) {
            coef = &a;       // a translation: the coefficient times the constant word
        } else if (a.isInput) {
            fail(tl, "an input alone needs a coefficient: COEF cannot reach 1.0, so write 0.5 * x with 'shift x2clamp'");
        } else {
            fail(tl, "a bare number is not a term: use a uniform for a translation, or number * input");
        }
        Term t;
        t.in = in ? in->input : -1;
        t.ref = coef->coef;
        if (negate) {
            if (!t.ref.literal) fail(tl, "a subtracted uniform is not supported: pass the negative value in the uniform");
            t.ref.value = -t.ref.value;
        }
        c.terms.push_back(t);
        if (eatP("+")) { negate = false; continue; }
        if (eatP("-")) { negate = true; continue; }
        break;
    }
}

int KParser::toRaw(double v, Loc l)
{
    if (v < -1.0 || v >= 1.0)
        fail(l, fmt("coefficient %g is outside [-1, 1): COEF cannot reach 1.0; scale with 'shift x2clamp' or split the term", v));
    long q = std::lround(v * 4096.0);
    if (q > 4095) q = 4095;
    if (std::fabs((double)q / 4096.0 - v) > 1e-9)
        d_.warn(l, fmt("coefficient %g stored as %g (13-bit steps of 1/4096)", v, (double)q / 4096.0));
    return (int)(q * 8);
}

void KParser::finish()
{
    for (int i = 0; i < k_.nOut; i++) {
        if (!chains_[(size_t)i].set) {
            for (auto &o : k_.outs)
                if (i >= o.first && i < o.first + o.count) {
                    fail(t_[0].loc, o.scalar ? "output '" + o.name + "' is never assigned"
                                              : fmt("output %s[%d] is never assigned", o.name.c_str(), i - o.first));
                }
        }
    }

    // COEF allocation: per-lane uniforms, then shared uniforms, then literals (shared, deduplicated)
    int perLane = 0, shared = 0;
    for (auto &u : k_.uniforms)
        if (!u.shared) { u.slot = perLane; perLane += u.count; }
    for (auto &u : k_.uniforms)
        if (u.shared) { u.slot = shared; shared += u.count; }
    k_.sharedCoef.assign((size_t)shared, 0);
    std::vector<int> litRaw;
    for (auto &c : chains_)
        for (auto &t : c.terms)
            if (t.ref.literal) {
                int raw = toRaw(t.ref.value, t.ref.loc);
                auto it = std::find(litRaw.begin(), litRaw.end(), raw);
                if (it == litRaw.end()) { litRaw.push_back(raw); it = litRaw.end() - 1; }
                t.ref.element = (int)(it - litRaw.begin());      // literal number, for the canonical COEF index
            }
    for (int raw : litRaw) k_.sharedCoef.push_back((int16_t)raw);
    sharedUniforms_ = shared;
    k_.coefPerLane = perLane;
    k_.coefShared = (int)k_.sharedCoef.size();
    if (perLane + k_.coefShared + 2 > kCoef) fail(t_[0].loc, "the kernel needs more COEF slots than the DSP has");
    k_.nofl = opt_.noflBit;

    schedule();
}

void KParser::schedule()
{
    auto canonCoef = [&](const Term &t) -> int {
        if (t.ref.literal) return k_.coefPerLane + sharedUniforms_ + t.ref.element;
        const KernelUniform &u = k_.uniforms[(size_t)t.ref.uniform];
        return u.shared ? k_.coefPerLane + u.slot + t.ref.element : u.slot + t.ref.element;
    };

    std::vector<Fields> lane((size_t)kMaxLaneSteps + 2);
    auto at = [&](int step) -> Fields & {
        if (step >= kMaxLaneSteps) fail(t_[0].loc, "the lane needs more than 64 steps");
        return lane[(size_t)step];
    };

    // reads: MRD of input k at step 1 + 2k, its value stored to MEMS k at step 3 + 2k
    for (int k = 0; k < k_.nIn; k++) {
        Fields &r = at(1 + 2 * k);
        r.mrd = true; r.table = true; r.adreb = true; r.nofl = true; r.masa = (unsigned)k;
        Fields &w = at(3 + 2 * k);
        w.iwt = true; w.iwa = (unsigned)k;
    }
    // MEMS k can be read one step after its IWT
    auto avail = [&](const Term &t) { return t.in < 0 ? 0 : 4 + 2 * t.in; };
    const int minMwt = 2 * k_.nIn + 1;       // no MWT where an MRD sits

    int prevEnd = 0, macs = 0;
    for (int r = 0; r < k_.nOut; r++) {
        Chain &c = chains_[(size_t)r];
        std::vector<Term> terms = c.terms;
        std::stable_sort(terms.begin(), terms.end(), [&](const Term &a, const Term &b) { return avail(a) < avail(b); });
        int len = (int)terms.size();
        int s = prevEnd;
        for (int j = 0; j < len; j++) s = std::max(s, avail(terms[(size_t)j]) - j);
        if (s + len < minMwt) s = minMwt - len;
        if (!((s + len) & 1)) ++s;           // the write step must be odd
        for (int j = 0; j < len; j++) {
            Fields &f = at(s + j);
            f.xsel = true;
            f.ira = terms[(size_t)j].in < 0 ? (unsigned)k_.nIn : (unsigned)terms[(size_t)j].in;
            f.ysel = 1;
            f.coef = (unsigned)canonCoef(terms[(size_t)j]);
            if (j == 0) f.zero = true; else f.bsel = true;
            ++macs;
        }
        Fields &w = at(s + len);
        w.mwt = true; w.table = true; w.adreb = true; w.nofl = true;
        w.masa = (unsigned)(k_.nIn + r);
        w.shift = c.shift;
        prevEnd = s + len;
    }
    k_.laneSteps = prevEnd + 1;            // prevEnd is odd, so this is even
    k_.terms = macs;
    k_.lane.clear();
    k_.laneText.clear();
    for (int i = 0; i < k_.laneSteps; i++) {
        uint64_t w = encode(lane[(size_t)i], opt_);
        k_.lane.push_back(w);
        k_.laneText.push_back(w ? stepText(w, i, opt_) : "");
    }
}

} // namespace

bool parseKernel(const std::string &src, const Defines &defs, const Options &opt, Diags &diags, Kernel &out)
{
    std::vector<Token> toks = lex(src, diags);
    if (diags.errors()) return false;
    KParser p(toks, diags, defs, opt, out);
    return p.run();
}

bool isKernelSource(const std::string &src)
{
    Diags d("<probe>");
    std::vector<Token> toks = lex(src, d);
    int depth = 0;
    for (const Token &t : toks) {
        if (t.kind == Tok::Punct && t.text == "{") ++depth;
        else if (t.kind == Tok::Punct && t.text == "}") --depth;
        else if (depth == 0 && t.kind == Tok::Ident && t.text == "kernel") return true;
    }
    return false;
}

int kernelMaxLanes(const Kernel &k, std::string *limiting)
{
    auto fits = [&](int n, const char **why) {
        if (kCounterSteps + n * k.laneSteps > kSteps) { *why = "steps"; return false; }
        if (n * (k.nIn + k.nOut) + 2 > kMadrs) { *why = "MADRS"; return false; }
        if (n * k.nIn + 2 > kMems) { *why = "MEMS"; return false; }
        if (n * k.coefPerLane + k.coefShared + 2 > kCoef) { *why = "COEF"; return false; }
        return true;
    };
    const char *why = "lanes";
    int n = 0;
    while (n < kMaxLanes && fits(n + 1, &why)) ++n;
    if (limiting) *limiting = n >= kMaxLanes ? "lanes" : why;
    return n;
}

std::string kernelReport(const Kernel &k)
{
    std::string limiting;
    int n = kernelMaxLanes(k, &limiting);
    auto lanesFor = [](int fixedUse, int perLane, int limit) -> std::string {
        if (perLane == 0) return "-";
        return std::to_string(std::max(0, (limit - fixedUse) / perLane));
    };
    std::string o;
    o += fmt("kernel %s: %d in, %d out, %d multiply-adds per lane\n", k.name.c_str(), k.nIn, k.nOut, k.terms);
    o += "resource  per lane  fixed  limit  lanes\n";
    o += fmt("steps     %-8d  %-5d  %-5d  %s\n", k.laneSteps, kCounterSteps, kSteps, lanesFor(kCounterSteps, k.laneSteps, kSteps).c_str());
    o += fmt("MADRS     %-8d  %-5d  %-5d  %s\n", k.nIn + k.nOut, 2, kMadrs, lanesFor(2, k.nIn + k.nOut, kMadrs).c_str());
    o += fmt("MEMS      %-8d  %-5d  %-5d  %s\n", k.nIn, 2, kMems, lanesFor(2, k.nIn, kMems).c_str());
    o += fmt("COEF      %-8d  %-5d  %-5d  %s\n", k.coefPerLane, k.coefShared + 2, kCoef,
             lanesFor(k.coefShared + 2, k.coefPerLane, kCoef).c_str());
    if (n == 0) {
        o += "lanes: 0, the kernel does not fit the DSP even once\n";
    } else {
        o += fmt("lanes: %d (%s stops the next one)\n", n, limiting.c_str());
        o += fmt("elements per sample: %d, or %d per second at 44.1 kHz, before the SH-2's batch start and wait\n", n, n * 44100);
    }
    return o;
}

std::string kernelListing(const Kernel &k)
{
    std::string o;
    o += fmt("; kernel %s: lane of %d steps, canonical slot numbers (lane 0)\n", k.name.c_str(), k.laneSteps);
    o += fmt("; MADRS in 0..%d, out %d..%d; MEMS in 0..%d, const %d; COEF: %d per lane, %d shared (numbered from %d)\n", k.nIn - 1,
             k.nIn, k.nIn + k.nOut - 1, k.nIn - 1, k.nIn, k.coefPerLane, k.coefShared, k.coefPerLane);
    for (const auto &u : k.uniforms)
        o += fmt("; uniform %s%s: %d element(s) at %s %d\n", u.name.c_str(), u.shared ? " (shared)" : "", u.count,
                 u.shared ? "shared slot" : "lane slot", u.slot);
    for (int i = 0; i < k.laneSteps; i++)
        if (k.lane[(size_t)i])
            o += fmt("%3d  %016llX  %s\n", i, (unsigned long long)k.lane[(size_t)i], k.laneText[(size_t)i].c_str());
    return o;
}

static std::string ident(const std::string &s)
{
    std::string o;
    for (char ch : s) o += std::isalnum((unsigned char)ch) ? (char)std::toupper((unsigned char)ch) : '_';
    return o;
}

std::string kernelHeader(const Kernel &k, const std::string &fileName)
{
    std::string id = ident(k.name);
    std::string h;
    h += "// Generated by srldspc from " + fileName + ". Do not edit.\n";
    h += "#ifndef SRLDSP_" + id + "_H\n#define SRLDSP_" + id + "_H\n\n#include <libavr/avr_kernel.h>\n\n";
    h += fmt("#define SRLDSP_%s_STEPS_PER_LANE %d\n", id.c_str(), k.laneSteps);
    for (size_t i = 0; i < k.uniforms.size(); i++)
        h += fmt("#define SRLDSP_%s_UNIFORM_%s %zu\n", id.c_str(), ident(k.uniforms[i].name).c_str(), i);
    h += "\nstatic const uint64_t SRLDSP_" + id + "_LANE[" + std::to_string(k.lane.size()) + "] = {";
    for (size_t i = 0; i < k.lane.size(); i++)
        h += fmt("\n    0x%016llXull,", (unsigned long long)k.lane[i]);
    h += "\n};\n\n";
    h += "static const int16_t SRLDSP_" + id + "_SHARED[" + std::to_string(std::max<size_t>(1, k.sharedCoef.size())) + "] = {";
    if (k.sharedCoef.empty()) h += " 0 ";
    for (int16_t v : k.sharedCoef) h += fmt(" %d,", v);
    h += " };\n\n";
    h += "static const AvrKernelUniform SRLDSP_" + id + "_UNIFORMS[" + std::to_string(std::max<size_t>(1, k.uniforms.size())) + "] = {\n";
    if (k.uniforms.empty()) h += "    { \"\", 0, 0, 0 },\n";
    for (const auto &u : k.uniforms)
        h += fmt("    { \"%s\", %d, %d, %d },\n", u.name.c_str(), u.shared ? 1 : 0, u.count, u.slot);
    h += "};\n\n";
    h += fmt("static const AvrKernel SRLDSP_%s = {\n    \"%s\", %d, %d, %d, %d, %d, %d, %d,\n    SRLDSP_%s_LANE, SRLDSP_%s_SHARED, SRLDSP_%s_UNIFORMS\n};\n\n#endif\n",
             id.c_str(), k.name.c_str(), k.nIn, k.nOut, k.laneSteps, k.coefPerLane, k.coefShared, (int)k.uniforms.size(), k.nofl,
             id.c_str(), id.c_str(), id.c_str());
    return h;
}

} // namespace srldsp::scsp
