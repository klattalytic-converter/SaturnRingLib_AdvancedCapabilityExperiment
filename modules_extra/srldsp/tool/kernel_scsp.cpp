#include "kernel_scsp.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <set>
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

// What an expression folds to. A number is a constant; a sum is a list of terms; the rest are the operands of a term.
struct Value {
    enum Kind { Num, Sum, Input, Coef, InArr, CoefArr } kind = Num;
    double num = 0;
    bool isInt = true;
    std::vector<Term> terms;     // Sum
    int in = 0;                  // Input: element number; InArr: index into Kernel::ins
    CoefRef coef;                // Coef
    int uniform = 0, elem = 0, depth = 0;   // CoefArr: dimensions indexed so far, and the row-major offset they give
    std::string name;            // InArr and CoefArr, for messages
    Loc loc;
};

// Parameter of an inline fn.
struct FnParam {
    enum Kind { Val, Stream, Coef } kind = Val;
    std::string name;
    bool array = false;          // Stream: i16[n]
    int count = 1;
    std::vector<int> dims;       // Coef
};

struct Fn {
    std::vector<FnParam> params;
    size_t body = 0, end = 0;    // token range of the body expression
};

int shiftMode(const std::string &s)
{
    if (s == "clamp") return 0;
    if (s == "x2clamp") return 1;
    if (s == "x2wrap") return 2;
    if (s == "wrap") return 3;
    return -1;
}

const char *const kStepsInKernelFile = "a kernel and a steps block cannot share a file: move the steps block to its own .sdsp file";

class KParser {
public:
    KParser(const std::vector<Token> &t, Diags &d, const Defines &defs, const Options &o, Kernel &k)
        : t_(t), d_(d), opt_(o), k_(k)
    {
        for (auto &kv : defs) {
            consts_[kv.first] = kv.second;
            defined_.insert(kv.first);
        }
    }

    bool run()
    {
        try {
            for (;;) {
                if (eatP(";")) continue;
                if (isId("const")) {
                    ++p_;
                    constDecl();
                } else if (isId("fn")) {
                    ++p_;
                    fnDecl();
                } else if (isId("kernel")) {
                    break;
                } else if (isId("steps")) {
                    fail(cur().loc, kStepsInKernelFile);
                } else if (isId("target")) {
                    fail(cur().loc, "'target' is gone: the file extension picks the dialect");
                } else {
                    fail(cur().loc, "expected 'kernel'");
                }
            }
            ++p_;
            signature();
            expectP("{");
            while (!isP("}")) {
                if (cur().kind == Tok::End) fail(cur().loc, "missing '}'");
                if (eatP(";")) continue;
                statement();
            }
            ++p_;
            while (eatP(";")) {}
            if (isId("steps")) fail(cur().loc, kStepsInKernelFile);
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
    int depth_ = 0;                          // open ( or [ : a newline inside is white space
    std::map<std::string, double> consts_, vars_;
    std::set<std::string> defined_;          // names set with -D: they win over a source const
    std::map<std::string, Value> lets_;      // let names and, inside a fn, its parameters
    std::map<std::string, Fn> fns_;
    std::set<std::string> active_;           // fns being inlined, to refuse recursion
    bool inFn_ = false;                      // a fn sees its parameters and the consts, not the kernel's names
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
    void expectId(const char *s) { if (!eatId(s)) fail(cur().loc, std::string("expected '") + s + "'"); }
    std::string ident(const char *what)
    {
        if (cur().kind != Tok::Ident) fail(cur().loc, std::string("expected ") + what);
        return t_[p_++].text;
    }
    // A statement ends at ';', at a token that starts a new line, or at '}'.
    void endStmt()
    {
        if (eatP(";")) return;
        if (cur().kind == Tok::End || isP("}") || cur().nlBefore) return;
        fail(cur().loc, "expected end of line or ';'");
    }
    // An operator continues an expression unless it starts a new line outside ( and [.
    bool isOp(const char *s) const { return isP(s) && !(cur().nlBefore && depth_ == 0); }
    struct Depth {
        int &d;
        int saved;
        Depth(int &d_, int v) : d(d_), saved(d_) { d = v; }
        ~Depth() { d = saved; }
    };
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

    // Expressions fold to a Value. The ladder is the cexpr one of the SCSP steps layer, over Values.
    Value binary(size_t level);
    Value apply(const std::string &op, const Value &a, const Value &b, Loc l);
    Value addSub(const Value &a, const Value &b, bool sub);
    Value mul(const Value &a, const Value &b);
    Value negate(const Value &v, Loc l);
    Value unary();
    Value primary();
    Value nameValue(const Token &tk);
    Value indexValue(Value v);
    Value block();
    Value ifExpr();
    Value matchExpr();
    Value pipeline(int *shift);
    void callArgs(std::vector<Value> &args);
    Value callFn(const std::string &name, std::vector<Value> args, Loc l);
    std::vector<Term> toSum(const Value &v);
    void skipBraces();
    void skipElse();
    void whole(const Value &v, Loc l);

    double cexprNum();
    int cint(const char *what, long long lo, long long hi);
    int bracketed(const char *what, long long lo, long long hi);

    void constDecl();
    void fnDecl();
    void signature();
    void streamType(KernelArray &a);
    void outputParam();
    void kernelParam();
    void statement();
    void forLoop();
    void letStmt();
    void assignment();
    void skipBlock();
    void finish();
    int toRaw(double v, Loc l);
    void schedule();
};

void KParser::whole(const Value &v, Loc l)
{
    if (v.kind != Value::Num || !v.isInt || v.num != std::floor(v.num)) fail(l, "bit operators need whole numbers");
}

double KParser::cexprNum()
{
    Loc l = cur().loc;
    Value v = binary(0);
    if (v.kind != Value::Num) fail(l, "expected a constant");
    return v.num;
}

int KParser::cint(const char *what, long long lo, long long hi)
{
    Loc l = cur().loc;
    double v = cexprNum();
    if (v != std::floor(v)) fail(l, std::string(what) + " must be a whole number");
    if (v < (double)lo || v > (double)hi) fail(l, fmt("%s %lld is out of range %lld..%lld", what, (long long)v, lo, hi));
    return (int)v;
}

// [ cexpr ] with a value in lo..hi.
int KParser::bracketed(const char *what, long long lo, long long hi)
{
    expectP("[");
    Depth g(depth_, depth_ + 1);
    int v = cint(what, lo, hi);
    expectP("]");
    return v;
}

// Operators by precedence, lowest first.
static const std::vector<std::vector<const char *>> kLadder = {
    {"|"}, {"^"}, {"&"}, {"==", "!=", "<=", ">=", "<", ">"}, {"<<", ">>"}, {"+", "-"}, {"*", "/", "%"}};
constexpr size_t kCompareLevel = 3;

Value KParser::binary(size_t level)
{
    if (level == kLadder.size()) return unary();
    Value a = binary(level + 1);
    for (;;) {
        const char *op = nullptr;
        for (const char *o : kLadder[level])
            if (isOp(o)) { op = o; break; }
        if (!op) return a;
        Loc l = cur().loc;
        ++p_;
        Value b = binary(level + 1);
        a = apply(op, a, b, l);
        if (level == kCompareLevel) return a;      // comparisons do not chain
    }
}

Value KParser::apply(const std::string &op, const Value &a, const Value &b, Loc l)
{
    if (op == "+" || op == "-") return addSub(a, b, op == "-");
    if (op == "*") return mul(a, b);
    if (a.kind != Value::Num || b.kind != Value::Num) fail(l, "'" + op + "' needs constants: a term is one coefficient times one input");
    Value r;
    r.loc = a.loc;
    double x = a.num, y = b.num;
    if (op == "/") {
        r.num = x / y;
        r.isInt = a.isInt && b.isInt && r.num == std::floor(r.num);
    } else if (op == "==") {
        r.num = x == y;
    } else if (op == "!=") {
        r.num = x != y;
    } else if (op == "<=") {
        r.num = x <= y;
    } else if (op == ">=") {
        r.num = x >= y;
    } else if (op == "<") {
        r.num = x < y;
    } else if (op == ">") {
        r.num = x > y;
    } else {
        whole(a, l);
        whole(b, l);
        long long i = (long long)x, j = (long long)y;
        if (op == "%") {
            if (j == 0) fail(l, "remainder by zero");
            r.num = (double)(i % j);
        } else if (op == "<<" || op == ">>") {
            if (j < 0 || j > 62) fail(l, "shift count must be 0..62");
            r.num = (double)(op == "<<" ? i << j : i >> j);
        } else if (op == "&") {
            r.num = (double)(i & j);
        } else if (op == "^") {
            r.num = (double)(i ^ j);
        } else {
            r.num = (double)(i | j);
        }
    }
    return r;
}

// The terms of a value that is a sum, or a lone coefficient (the coefficient times the constant word).
std::vector<Term> KParser::toSum(const Value &v)
{
    switch (v.kind) {
    case Value::Sum: return v.terms;
    case Value::Coef: {
        Term t;
        t.ref = v.coef;
        return {t};
    }
    case Value::Num:
        fail(v.loc, "a bare number is not a term: use a uniform for a translation, or number * input");
    case Value::Input:
        fail(v.loc, "an input alone needs a coefficient: COEF cannot reach 1.0, so write 0.5 * x |> x2clamp");
    default:
        fail(v.loc, "'" + v.name + "' is an array: index every element");
    }
}

Value KParser::addSub(const Value &a, const Value &b, bool sub)
{
    Value r;
    r.loc = a.loc;
    if (a.kind == Value::Num && b.kind == Value::Num) {
        r.num = sub ? a.num - b.num : a.num + b.num;
        r.isInt = a.isInt && b.isInt;
        return r;
    }
    r.kind = Value::Sum;
    r.terms = toSum(a);
    std::vector<Term> rhs = toSum(b);
    for (Term &t : rhs) {
        if (!sub) continue;
        if (!t.ref.literal) fail(t.ref.loc, "a subtracted uniform is not supported: pass the negative value in the uniform");
        t.ref.value = -t.ref.value;
    }
    r.terms.insert(r.terms.end(), rhs.begin(), rhs.end());
    return r;
}

// One term: a coefficient (a number or a coef element) times one input element.
Value KParser::mul(const Value &a, const Value &b)
{
    Value r;
    r.loc = a.loc;
    if (a.kind == Value::Num && b.kind == Value::Num) {
        r.num = a.num * b.num;
        r.isInt = a.isInt && b.isInt;
        return r;
    }
    auto coefLike = [](const Value &v) { return v.kind == Value::Num || v.kind == Value::Coef; };
    const Value *coef = nullptr, *in = nullptr;
    if (coefLike(a) && b.kind == Value::Input) { coef = &a; in = &b; }
    else if (a.kind == Value::Input && coefLike(b)) { coef = &b; in = &a; }
    else if (a.kind == Value::Input && b.kind == Value::Input)
        fail(a.loc, "two inputs cannot be multiplied: each term is one coefficient times one input");
    else if (a.kind == Value::InArr || a.kind == Value::CoefArr) fail(a.loc, "'" + a.name + "' is an array: index every element");
    else if (b.kind == Value::InArr || b.kind == Value::CoefArr) fail(b.loc, "'" + b.name + "' is an array: index every element");
    else fail(a.loc, "each term is one coefficient times one input");
    Term t;
    t.in = in->in;
    if (coef->kind == Value::Num) {
        t.ref.literal = true;
        t.ref.value = coef->num;
        t.ref.loc = coef->loc;
    } else {
        t.ref = coef->coef;
    }
    r.kind = Value::Sum;
    r.terms.push_back(t);
    return r;
}

Value KParser::negate(const Value &v, Loc l)
{
    Value r = v;
    switch (v.kind) {
    case Value::Num: r.num = -v.num; break;
    case Value::Input: fail(l, "negate the coefficient, not the input: write -0.5 * x");
    case Value::Sum:
        for (Term &t : r.terms) {
            if (!t.ref.literal) fail(l, "a uniform cannot be negated here: pass the negative value in the uniform");
            t.ref.value = -t.ref.value;
        }
        break;
    case Value::Coef: fail(l, "a uniform cannot be negated here: pass the negative value in the uniform");
    default: fail(l, "'" + v.name + "' is an array: index every element");
    }
    return r;
}

Value KParser::unary()
{
    Loc l = cur().loc;
    if (eatP("-")) return negate(unary(), l);
    if (eatP("+")) return unary();
    if (eatP("~")) {
        Value v = unary();
        whole(v, l);
        v.num = (double)~(long long)v.num;
        return v;
    }
    if (eatP("!")) {
        Value v = unary();
        if (v.kind != Value::Num) fail(l, "'!' needs a constant");
        v.num = v.num == 0 ? 1 : 0;
        v.isInt = true;
        return v;
    }
    return primary();
}

Value KParser::primary()
{
    const Token &k = cur();
    Value v;
    v.loc = k.loc;
    if (k.kind == Tok::Int) { ++p_; v.num = (double)k.ival; return v; }
    if (k.kind == Tok::Real) { ++p_; v.num = k.rval; v.isInt = false; return v; }
    if (isP("(")) {
        ++p_;
        Depth g(depth_, depth_ + 1);
        Value r = pipeline(nullptr);
        expectP(")");
        r.loc = k.loc;
        return r;
    }
    if (isP("{")) return block();
    if (k.kind != Tok::Ident) fail(k.loc, "expected a number, a name or '('");
    if (k.text == "if") return ifExpr();
    if (k.text == "match") return matchExpr();
    ++p_;
    if (isP("(") && fns_.count(k.text)) {
        ++p_;
        std::vector<Value> args;
        callArgs(args);
        return callFn(k.text, std::move(args), k.loc);
    }
    if (isP("(")) fail(k.loc, "unknown function '" + k.text + "'");
    return indexValue(nameValue(k));
}

Value KParser::nameValue(const Token &tk)
{
    const std::string &n = tk.text;
    Value v;
    v.loc = tk.loc;
    auto var = vars_.find(n);
    if (var != vars_.end()) { v.num = var->second; return v; }
    auto let = lets_.find(n);
    if (let != lets_.end()) { v = let->second; v.loc = tk.loc; return v; }
    auto c = consts_.find(n);
    if (c != consts_.end()) { v.num = c->second; v.isInt = c->second == std::floor(c->second); return v; }
    if (!inFn_) {
        int u = uniformIndex(n);
        if (u >= 0) {
            const KernelUniform &U = k_.uniforms[(size_t)u];
            if (U.dims.empty()) {
                v.kind = Value::Coef;
                v.coef.uniform = u;
                v.coef.loc = tk.loc;
            } else {
                v.kind = Value::CoefArr;
                v.uniform = u;
                v.name = n;
            }
            return v;
        }
        int in = findArray(k_.ins, n);
        if (in >= 0) {
            if (k_.ins[(size_t)in].scalar) {
                v.kind = Value::Input;
                v.in = k_.ins[(size_t)in].first;
            } else {
                v.kind = Value::InArr;
                v.in = in;
                v.name = n;
            }
            return v;
        }
        if (findArray(k_.outs, n) >= 0) fail(tk.loc, "'" + n + "' is an output and cannot be read");
    }
    fail(tk.loc, "unknown name '" + n + "'");
}

// Applies the [i] suffixes that follow a name.
Value KParser::indexValue(Value v)
{
    while (isP("[")) {
        Loc l = cur().loc;
        if (v.kind == Value::CoefArr) {
            const KernelUniform &U = k_.uniforms[(size_t)v.uniform];
            int dim = U.dims[(size_t)v.depth];
            v.elem = v.elem * dim + bracketed("index", 0, dim - 1);
            if (++v.depth == (int)U.dims.size()) {
                Value e;
                e.kind = Value::Coef;
                e.loc = v.loc;
                e.coef.uniform = v.uniform;
                e.coef.element = v.elem;
                e.coef.loc = v.loc;
                v = e;
            }
        } else if (v.kind == Value::InArr) {
            const KernelArray &A = k_.ins[(size_t)v.in];
            Value e;
            e.kind = Value::Input;
            e.loc = v.loc;
            e.in = A.first + bracketed("index", 0, A.count - 1);
            v = e;
        } else {
            fail(l, "this is not an array");
        }
    }
    return v;
}

// { let NAME = e  ...  e }: the value is the last expression; lets are local to the block.
Value KParser::block()
{
    Loc l = cur().loc;
    expectP("{");
    Depth g(depth_, 0);
    auto saved = lets_;
    while (isId("let")) {
        ++p_;
        letStmt();
    }
    Value v = pipeline(nullptr);
    expectP("}");
    lets_ = saved;
    v.loc = l;
    return v;
}

// Skips one balanced { ... } without evaluating it.
void KParser::skipBraces()
{
    expectP("{");
    int depth = 1;
    while (depth) {
        if (cur().kind == Tok::End) fail(cur().loc, "missing '}'");
        if (isP("{")) ++depth;
        if (isP("}")) --depth;
        ++p_;
    }
}

// Skips what follows 'else' without evaluating it.
void KParser::skipElse()
{
    if (!isId("if")) { skipBraces(); return; }
    while (cur().kind != Tok::End && !isP("{")) ++p_;
    skipBraces();
    expectId("else");
    skipElse();
}

// Only the chosen branch is evaluated, so the other may use terms that would not build.
Value KParser::ifExpr()
{
    expectId("if");
    bool pick = cexprNum() != 0;
    Value out;
    if (pick) out = block(); else skipBraces();
    expectId("else");
    if (!pick) return isId("if") ? ifExpr() : block();
    skipElse();
    return out;
}

Value KParser::matchExpr()
{
    expectId("match");
    Loc sl = cur().loc;
    double sel = cexprNum();
    if (sel != std::floor(sel)) fail(sl, "match needs a whole number");
    long long x = (long long)sel;
    expectP("{");
    Depth g(depth_, 1);
    bool done = false, sawDefault = false;
    Value out;
    while (!isP("}")) {
        Loc pl = cur().loc;
        bool hit = false;
        if (isId("_")) {
            ++p_;
            hit = true;
            sawDefault = true;
        } else if (cur().kind == Tok::Int) {
            long long lo = cur().ival, hi = lo + 1;
            ++p_;
            if (eatP("..")) {
                if (cur().kind != Tok::Int) fail(cur().loc, "expected a number after '..'");
                hi = cur().ival;
                ++p_;
            }
            hit = x >= lo && x < hi;          // a range ends before its last number, as in for
        } else {
            fail(pl, "expected a number, a range or '_'");
        }
        expectP("=>");
        if (hit && !done) {
            out = pipeline(nullptr);
            done = true;
        } else if (isP("{")) {
            skipBraces();
        } else {
            int nest = 0;                     // skip an expression arm up to its ',' or '}'
            while (cur().kind != Tok::End && !(nest == 0 && (isP(",") || isP("}")))) {
                if (isP("(") || isP("[") || isP("{")) ++nest;
                if (isP(")") || isP("]") || isP("}")) --nest;
                ++p_;
            }
        }
        if (!eatP(",")) break;
    }
    expectP("}");
    if (!sawDefault) fail(sl, "match needs a '_' arm");
    return out;
}

// sum { |> stage }. A shift mode as the last stage goes to *shift; where that is null a shift mode is an error.
Value KParser::pipeline(int *shift)
{
    Value v = binary(0);
    while (isOp("|>")) {
        ++p_;
        Loc sl = cur().loc;
        std::string name = ident("a function or a shift mode");
        int mode = shiftMode(name);
        if (mode >= 0) {
            if (!shift) fail(sl, "a shift mode can only end the expression of an output");
            *shift = mode;
            if (isOp("|>")) fail(cur().loc, "a shift mode ends the pipeline: put '|> " + name + "' last");
            break;
        }
        if (!fns_.count(name)) fail(sl, "unknown function '" + name + "'");
        std::vector<Value> args{v};
        if (eatP("(")) callArgs(args);
        v = callFn(name, std::move(args), sl);
    }
    return v;
}

// The arguments after an open '(', up to and including the ')'.
void KParser::callArgs(std::vector<Value> &args)
{
    Depth g(depth_, depth_ + 1);
    if (!isP(")")) {
        do args.push_back(pipeline(nullptr)); while (eatP(","));
    }
    expectP(")");
}

// Inlines a fn: its parameters are bound to the arguments and nothing else of the caller is visible.
Value KParser::callFn(const std::string &name, std::vector<Value> args, Loc l)
{
    const Fn &f = fns_.at(name);
    if (active_.count(name)) fail(l, "fn '" + name + "' calls itself: fns are inlined and cannot recurse");
    if (args.size() != f.params.size())
        fail(l, fmt("fn '%s' takes %zu argument(s), not %zu", name.c_str(), f.params.size(), args.size()));
    std::map<std::string, Value> bound;
    for (size_t i = 0; i < args.size(); i++) {
        const FnParam &p = f.params[i];
        const Value &a = args[i];
        auto bad = [&](const std::string &want) {
            fail(a.loc, "argument '" + p.name + "' of '" + name + "' must be " + want);
        };
        if (p.kind == FnParam::Stream) {
            if (p.array) {
                if (a.kind != Value::InArr || k_.ins[(size_t)a.in].count != p.count) bad(fmt("an i16[%d] input", p.count));
            } else if (a.kind != Value::Input) {
                bad("an i16 input element");
            }
        } else if (p.kind == FnParam::Coef) {
            if (p.dims.empty()) {
                if (a.kind != Value::Coef) bad("a coef element");
            } else {
                const KernelUniform *U = a.kind == Value::CoefArr ? &k_.uniforms[(size_t)a.uniform] : nullptr;
                if (!U || !std::equal(U->dims.begin() + a.depth, U->dims.end(), p.dims.begin(), p.dims.end())) bad("a coef array of the same shape");
            }
        } else if (a.kind == Value::InArr || a.kind == Value::CoefArr) {
            bad("a value: index every element");
        }
        bound[p.name] = a;
    }
    auto savedLets = std::move(lets_);
    auto savedVars = std::move(vars_);
    size_t savedP = p_;
    bool savedIn = inFn_;
    lets_ = std::move(bound);
    vars_.clear();
    inFn_ = true;
    active_.insert(name);
    p_ = f.body;
    Value v;
    {
        Depth g(depth_, 0);
        v = pipeline(nullptr);
    }
    if (p_ != f.end) fail(cur().loc, "expected the end of the fn body");
    active_.erase(name);
    inFn_ = savedIn;
    p_ = savedP;
    vars_ = std::move(savedVars);
    lets_ = std::move(savedLets);
    v.loc = l;
    return v;
}

void KParser::constDecl()
{
    std::string n = ident("a name");
    expectP("=");
    double v = cexprNum();
    endStmt();
    if (!defined_.count(n)) consts_[n] = v;      // -D wins over the source
}

// fn NAME(params) = expr
void KParser::fnDecl()
{
    Loc nl = cur().loc;
    std::string name = ident("a fn name");
    if (fns_.count(name)) fail(nl, "fn '" + name + "' is declared twice");
    Fn f;
    expectP("(");
    if (!isP(")")) {
        do {
            FnParam p;
            p.name = ident("a parameter name");
            expectP(":");
            if (eatId("val")) {
                p.kind = FnParam::Val;
            } else if (isId("i16") || isId("f16")) {
                KernelArray a;
                streamType(a);
                p.kind = FnParam::Stream;
                p.array = !a.scalar;
                p.count = a.count;
            } else {
                if (isId("shared")) ++p_;
                if (!eatId("coef")) fail(cur().loc, "expected i16, coef or val");
                p.kind = FnParam::Coef;
                while (isP("[")) p.dims.push_back(bracketed("array size", 1, 64));
            }
            f.params.push_back(p);
        } while (eatP(","));
    }
    expectP(")");
    expectP("=");
    // The body runs to the end of the statement: ';', a new line that does not continue it, or an unmatched '}'.
    f.body = p_;
    auto continues = [](const Token &t) {
        static const char *ops[] = {"+", "-", "*", "/", "%", "&", "|", "^", "~", "!", "<", ">", "<<", ">>", "==", "!=", "<=", ">=",
                                    ",", "=", "|>", "->", "=>", "+=", ".."};
        if (t.kind == Tok::Ident) return t.text == "else";
        for (const char *o : ops) if (t.kind == Tok::Punct && t.text == o) return true;
        return false;
    };
    int nest = 0;
    size_t i = p_;
    for (; t_[i].kind != Tok::End; i++) {
        const Token &t = t_[i];
        bool punct = t.kind == Tok::Punct;
        if (nest == 0 && i > f.body) {
            if (punct && t.text == ";") break;
            if (t.nlBefore && !continues(t_[i - 1]) && !(t.kind == Tok::Ident && t.text == "else")) break;
        }
        if (punct && (t.text == "(" || t.text == "[" || t.text == "{")) ++nest;
        else if (punct && (t.text == ")" || t.text == "]" || t.text == "}") && nest-- == 0) break;
    }
    if (i == f.body) fail(cur().loc, "expected the body of the fn");
    f.end = i;
    p_ = i;
    endStmt();
    fns_[name] = f;
}

// i16 or i16[n]; f16 is refused until S2b.
void KParser::streamType(KernelArray &a)
{
    Loc tl = cur().loc;
    std::string ty = ident("a type");
    if (ty == "f16") fail(tl, "f16 elements are not supported yet; use i16");
    if (ty != "i16") fail(tl, "expected i16, i16[n] or coef");
    if (isP("[")) {
        a.count = bracketed("array size", 1, 31);
        a.scalar = false;
    }
}

// NAME: i16[n]  |  NAME: coef[..]  |  NAME: shared coef[..]
void KParser::kernelParam()
{
    Loc l = cur().loc;
    if (cur().kind == Tok::Ident && t_[p_ + 1].kind == Tok::Ident &&
        (cur().text == "in" || cur().text == "out" || cur().text == "uniform" || cur().text == "shared"))
        fail(l, "'" + cur().text + "' is gone: the type says where a value lives. Write 'x: i16', 'm: coef[3][4]' or "
                "'l: shared coef[3]', and name the outputs after '->'");
    std::string name = ident("a parameter name");
    expectP(":");
    Loc tl = cur().loc;
    bool shared = eatId("shared");
    if (isId("coef")) {
        ++p_;
        KernelUniform u;
        u.name = name;
        u.shared = shared;
        while (isP("[")) {
            int d = bracketed("array size", 1, 64);
            u.dims.push_back(d);
            u.count *= d;
        }
        if (nameTaken(name)) fail(l, "'" + name + "' is declared twice");
        k_.uniforms.push_back(u);
        return;
    }
    if (shared) fail(tl, "shared on a stream: only a coef can be shared");
    KernelArray a;
    a.name = name;
    streamType(a);
    if (nameTaken(name)) fail(l, "'" + name + "' is declared twice");
    a.first = k_.nIn;
    k_.nIn += a.count;
    k_.ins.push_back(a);
}

// NAME: i16[n]
void KParser::outputParam()
{
    Loc l = cur().loc;
    KernelArray a;
    a.name = ident("an output name");
    expectP(":");
    if (isId("shared") || isId("coef")) fail(cur().loc, "an output is a stream: i16 or i16[n]");
    streamType(a);
    if (nameTaken(a.name)) fail(l, "'" + a.name + "' is declared twice");
    a.first = k_.nOut;
    k_.nOut += a.count;
    k_.outs.push_back(a);
}

// NAME(params) -> outputs
void KParser::signature()
{
    k_.name = ident("a kernel name");
    expectP("(");
    while (!isP(")")) {
        kernelParam();
        if (!eatP(",")) break;
    }
    expectP(")");
    if (!isP("->")) fail(cur().loc, "expected '->': a kernel names its outputs after the parameters, as in '-> o: i16[3]'");
    ++p_;
    if (eatP("(")) {
        while (!isP(")")) {
            outputParam();
            if (!eatP(",")) break;
        }
        expectP(")");
    } else {
        outputParam();
    }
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
        constDecl();
    } else if (isId("let")) {
        ++p_;
        letStmt();
    } else if (isId("for")) {
        ++p_;
        forLoop();
    } else {
        assignment();
    }
}

// let NAME = expr
void KParser::letStmt()
{
    Loc l = cur().loc;
    std::string n = ident("a name");
    if (lets_.count(n) || vars_.count(n) || consts_.count(n) || nameTaken(n)) fail(l, "'" + n + "' is declared twice");
    expectP("=");
    Value v = pipeline(nullptr);
    endStmt();
    lets_[n] = v;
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
    auto outer = lets_;
    for (int i = lo; i < hi; i++) {
        if (++iterations_ > 4096) fail(t_[bodyStart].loc, "loops unroll to more than 4096 iterations");
        vars_[var] = i;
        p_ = bodyStart;
        Depth g(depth_, 0);
        while (p_ < bodyEnd) {
            if (!eatP(";")) statement();
        }
        lets_ = outer;         // a let lives for one iteration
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
    if (!A.scalar) idx = bracketed("index", 0, A.count - 1);
    expectP("=");
    Chain &c = chains_[(size_t)(A.first + idx)];
    if (c.set) fail(l, fmt("%s[%d] is assigned twice", name.c_str(), idx));
    c.set = true;
    int shift = -1;
    Value v = pipeline(&shift);
    if (isId("shift") && !cur().nlBefore) fail(cur().loc, "'shift' is gone: end the pipeline with '|> x2clamp'");
    c.terms = toSum(v);
    if (shift >= 0) c.shift = (unsigned)shift;
    endStmt();
}

int KParser::toRaw(double v, Loc l)
{
    if (v < -1.0 || v >= 1.0)
        fail(l, fmt("coefficient %g is outside [-1, 1): COEF cannot reach 1.0; scale with '|> x2clamp' or split the term", v));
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
