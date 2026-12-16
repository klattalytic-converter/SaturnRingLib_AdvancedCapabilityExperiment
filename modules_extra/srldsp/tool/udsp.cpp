#include "udsp.hpp"
#include <cctype>
#include <cstdio>
#include <sstream>
#include "scu.hpp"
#include "scuasm/scu_asm.hpp"

namespace srldsp::udsp {
namespace {

struct Scanner {
    const std::string &s;
    size_t i = 0;
    int line = 1;
    std::vector<std::string> out;     // one entry per source line
    explicit Scanner(const std::string &src) : s(src)
    {
        int n = 1;
        for (char c : src) if (c == '\n') ++n;
        out.assign(size_t(n), "");
    }
    bool end() const { return i >= s.size(); }
    char cur() const { return s[i]; }
    void adv() { if (s[i] == '\n') ++line; ++i; }
    bool atLineComment() const { return cur() == '/' && i + 1 < s.size() && s[i + 1] == '/'; }
    void skipWs()
    {
        while (!end()) {
            if (std::isspace((unsigned char)cur())) adv();
            else if (atLineComment()) { while (!end() && cur() != '\n') adv(); }
            else break;
        }
    }
    std::string ident()
    {
        std::string r;
        while (!end() && (std::isalnum((unsigned char)cur()) || cur() == '_')) { r += cur(); adv(); }
        return r;
    }
};

// Integer expressions: + - * / % << >> & | ^ ~ ( ), decimal, 0x, 0b, $hex, names of earlier constants and -D values.
struct Expr {
    const std::string &t;
    size_t i = 0;
    const std::map<std::string, int64_t> &names;
    std::string err;
    Expr(const std::string &text, const std::map<std::string, int64_t> &n) : t(text), names(n) {}
    void ws() { while (i < t.size() && std::isspace((unsigned char)t[i])) ++i; }
    bool eat(const char *op)
    {
        ws();
        size_t n = std::char_traits<char>::length(op);
        if (t.compare(i, n, op) == 0) { i += n; return true; }
        return false;
    }
    int64_t primary()
    {
        ws();
        if (i >= t.size()) { err = "expression ends too early"; return 0; }
        if (eat("(")) { int64_t v = orx(); if (!eat(")")) err = "missing )"; return v; }
        if (eat("-")) return -primary();
        if (eat("+")) return primary();
        if (eat("~")) return ~primary();
        if (t[i] == '$' || std::isdigit((unsigned char)t[i])) {
            int base = 10;
            if (t[i] == '$') { base = 16; ++i; }
            else if (t.compare(i, 2, "0x") == 0 || t.compare(i, 2, "0X") == 0) { base = 16; i += 2; }
            else if (t.compare(i, 2, "0b") == 0) { base = 2; i += 2; }
            size_t st = i;
            int64_t v = 0;
            while (i < t.size() && std::isxdigit((unsigned char)t[i])) {
                int d = std::isdigit((unsigned char)t[i]) ? t[i] - '0' : std::tolower((unsigned char)t[i]) - 'a' + 10;
                if (d >= base) break;
                v = v * base + d;
                ++i;
            }
            if (i == st) err = "bad number";
            return v;
        }
        if (std::isalpha((unsigned char)t[i]) || t[i] == '_') {
            std::string n;
            while (i < t.size() && (std::isalnum((unsigned char)t[i]) || t[i] == '_')) n += t[i++];
            auto it = names.find(n);
            if (it == names.end()) { err = "unknown name '" + n + "'"; return 0; }
            return it->second;
        }
        err = std::string("unexpected '") + t[i] + "'";
        return 0;
    }
    int64_t mul()
    {
        int64_t v = primary();
        for (;;) {
            if (eat("*")) v *= primary();
            else if (eat("/")) { int64_t d = primary(); if (!d) { err = "division by zero"; return 0; } v /= d; }
            else if (eat("%")) { int64_t d = primary(); if (!d) { err = "division by zero"; return 0; } v %= d; }
            else return v;
        }
    }
    int64_t add()
    {
        int64_t v = mul();
        for (;;) {
            if (eat("+")) v += mul();
            else if (eat("-")) v -= mul();
            else return v;
        }
    }
    int64_t shift()
    {
        int64_t v = add();
        for (;;) {
            if (eat("<<")) v <<= add();
            else if (eat(">>")) v >>= add();
            else return v;
        }
    }
    int64_t andx()
    {
        int64_t v = shift();
        while (true) { ws(); if (i < t.size() && t[i] == '&') { ++i; v &= shift(); } else return v; }
    }
    int64_t orx()
    {
        int64_t v = andx();
        for (;;) {
            ws();
            if (i < t.size() && t[i] == '|') { ++i; v |= andx(); }
            else if (i < t.size() && t[i] == '^') { ++i; v ^= andx(); }
            else return v;
        }
    }
};

} // namespace

bool compile(const std::string &src, bool plainAsm, const std::string &name, const Defines &defs, Diags &diags, Program &out)
{
    out = Program{};
    out.name = name;
    std::map<std::string, int64_t> names;
    for (auto &d : defs) names[d.first] = (int64_t)d.second;

    if (plainAsm) {
        out.asmSource = src;
    } else {
        Scanner sc(src);
        bool ok = true, sawAsm = false;
        while (true) {
            sc.skipWs();
            if (sc.end()) break;
            Loc at{sc.line, 1};
            std::string kw = sc.ident();
            if (kw == "const") {
                sc.skipWs();
                std::string n = sc.ident();
                sc.skipWs();
                if (n.empty() || sc.end() || sc.cur() != '=') { diags.error(at, "expected: const NAME = value;"); ok = false; break; }
                sc.adv();
                std::string text;
                // the value ends at ';', a newline or a // comment
                while (!sc.end() && sc.cur() != ';' && sc.cur() != '\n' && !sc.atLineComment()) {
                    text += sc.cur();
                    sc.adv();
                }
                if (!sc.end() && sc.cur() == ';') sc.adv();
                Expr e(text, names);
                int64_t v = e.orx();
                e.ws();
                if (e.err.empty() && e.i < text.size()) e.err = "unexpected '" + text.substr(e.i, 1) + "'";
                if (!e.err.empty()) { diags.error(at, "const " + n + ": " + e.err); ok = false; continue; }
                bool dup = false;
                for (const Const &c : out.consts) dup = dup || c.name == n;
                if (dup) { diags.error(at, "const " + n + " is defined twice"); ok = false; continue; }
                if (defs.count(n)) v = (int64_t)defs.at(n);     // -D overrides the source
                names[n] = v;
                out.consts.push_back({n, v, at.line});
                sc.out[size_t(at.line - 1)] += n + " = " + std::to_string(v);
            } else if (kw == "asm") {
                sc.skipWs();
                if (sc.end() || sc.cur() != '{') { diags.error(at, "expected { after asm"); ok = false; break; }
                sc.adv();
                sawAsm = true;
                int depth = 1;
                bool comment = false;
                while (!sc.end()) {
                    char c = sc.cur();
                    if (c == '\n') { comment = false; sc.adv(); continue; }
                    if (!comment) {
                        if (c == ';') comment = true;
                        else if (c == '{') ++depth;
                        else if (c == '}' && --depth == 0) break;
                    }
                    sc.out[size_t(sc.line - 1)] += c;
                    sc.adv();
                }
                if (sc.end()) { diags.error(at, "asm { is never closed"); ok = false; break; }
                sc.adv();
            } else {
                diags.error(at, kw.empty() ? std::string("unexpected '") + sc.cur() + "'" : "unknown statement '" + kw + "' (expected const or asm)");
                ok = false;
                break;
            }
        }
        if (!ok) return false;
        for (auto &l : sc.out) { out.asmSource += l; out.asmSource += '\n'; }
        if (!sawAsm) {
            diags.error({1, 1}, "the file has no asm block");
            return false;
        }
    }

    std::string errs;
    if (!scuAssemble(out.asmSource, out.words, errs, &out.lines)) {
        std::istringstream is(errs);
        std::string l;
        bool any = false;
        while (std::getline(is, l)) {
            int ln = 0, col = 0, n = 0;
            if (std::sscanf(l.c_str(), "[line %d col %d] error%n", &ln, &col, &n) == 2 && n > 0) {
                std::string rest = l.substr((size_t)n);
                while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
                diags.error({ln, col}, rest);
            } else if (!l.empty()) {
                diags.error({1, 1}, l);
            }
            any = true;
        }
        if (!any) diags.error({1, 1}, "the assembler failed");
        return false;
    }
    std::vector<Loc> at(out.lines.size());
    for (size_t i = 0; i < at.size(); ++i) at[i] = {out.lines[i], 1};
    scu::check(out.words, diags, at);
    return diags.errors() == 0;
}

std::string listing(const Program &p)
{
    std::string o = "; " + p.name + ": " + std::to_string(p.words.size()) + " of 256 words\n; word  hex         instruction                                  source line\n";
    char buf[160];
    for (size_t i = 0; i < p.words.size(); ++i) {
        std::string d = scu::disasm(p.words[i]);
        int ln = i < p.lines.size() ? p.lines[i] : 0;
        std::snprintf(buf, sizeof buf, "%4zu  0x%08x  %-42s  %d", i, p.words[i], d.c_str(), ln);
        o += buf;
        o += "\n";
    }
    return o;
}

static std::string ident(const std::string &s)
{
    std::string o;
    for (char ch : s) o += std::isalnum((unsigned char)ch) ? (char)std::toupper((unsigned char)ch) : '_';
    if (o.empty() || std::isdigit((unsigned char)o[0])) o = "_" + o;
    return o;
}

std::string header(const Program &p, const std::string &fileName)
{
    std::string id = ident(p.name);
    char buf[160];
    std::string h = "// Generated by srldspc from " + fileName + ". Do not edit.\n";
    h += "#ifndef SRLDSP_" + id + "_H\n#define SRLDSP_" + id + "_H\n\n#include <stdint.h>\n#include <srldsp/srldsp.h>\n\n";
    std::snprintf(buf, sizeof buf, "#define SRLDSP_%s_WORDS %zu\n", id.c_str(), p.words.size());
    h += buf;
    for (const Const &c : p.consts) {
        std::snprintf(buf, sizeof buf, "#define %s_%s %lldLL\n", id.c_str(), ident(c.name).c_str(), (long long)c.value);
        h += buf;
    }
    h += "\n// SCU DSP program RAM words, in the order the DSP reads them.\n";
    h += "static const uint32_t SRLDSP_" + id + "_CODE[" + std::to_string(p.words.size()) + "] = {";
    for (size_t i = 0; i < p.words.size(); ++i) {
        if (i % 4 == 0) h += "\n    ";
        std::snprintf(buf, sizeof buf, "0x%08xu,", p.words[i]);
        h += buf;
        h += (i % 4 == 3) ? "" : " ";
    }
    h += "\n};\n\n";
    h += "static const SrlDspImage SRLDSP_" + id + " = { \"" + p.name + "\", SRLDSP_TARGET_SCU, " + std::to_string(p.words.size() * 4) +
         ", (const unsigned char *)SRLDSP_" + id + "_CODE };\n\n#endif\n";
    return h;
}

} // namespace srldsp::udsp
