#include "lexer.hpp"
#include <cctype>
#include <cstdlib>

namespace srldsp {

namespace {

bool isIdStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
bool isIdChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

int hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

std::vector<Token> lex(const std::string &s, Diags &diags)
{
    std::vector<Token> out;
    size_t i = 0;
    int line = 1, col = 1;
    bool nl = false;   // saw a newline since the last token
    auto adv = [&](size_t n = 1) {
        while (n--) {
            if (i < s.size() && s[i] == '\n') { ++line; col = 1; }
            else ++col;
            ++i;
        }
    };

    while (i < s.size()) {
        char c = s[i];
        if (c == '\n') nl = true;
        if (std::isspace((unsigned char)c)) { adv(); continue; }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') adv();
            continue;
        }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            Loc start{line, col};
            adv(2);
            while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) { if (s[i] == '\n') nl = true; adv(); }
            if (i + 1 >= s.size()) { diags.error(start, "unterminated comment"); i = s.size(); break; }
            adv(2);
            continue;
        }

        Token t;
        t.loc = {line, col};
        t.nlBefore = nl;
        nl = false;
        if (isIdStart(c)) {
            size_t b = i;
            while (i < s.size() && isIdChar(s[i])) adv();
            t.kind = Tok::Ident;
            t.text = s.substr(b, i - b);
        } else if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]))) {
            size_t b = i;
            bool real = false;
            if (c == '0' && i + 1 < s.size() && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
                adv(2);
                while (i < s.size() && hexVal(s[i]) >= 0) adv();
            } else {
                while (i < s.size() && std::isdigit((unsigned char)s[i])) adv();
                if (i + 1 < s.size() && s[i] == '.' && s[i + 1] != '.') { real = true; adv(); while (i < s.size() && std::isdigit((unsigned char)s[i])) adv(); }
            }
            t.text = s.substr(b, i - b);
            if (real) { t.kind = Tok::Real; t.rval = std::strtod(t.text.c_str(), nullptr); }
            else { t.kind = Tok::Int; t.ival = std::strtoll(t.text.c_str(), nullptr, 0); t.rval = (double)t.ival; }
        } else if (c == '"') {
            adv();
            std::string v;
            bool closed = false;
            while (i < s.size()) {
                char d = s[i];
                if (d == '"') { adv(); closed = true; break; }
                if (d == '\n') break;
                if (d == '\\' && i + 1 < s.size()) {
                    char e = s[i + 1];
                    if (e == 'x' && i + 3 < s.size() && hexVal(s[i + 2]) >= 0 && hexVal(s[i + 3]) >= 0) {
                        v += (char)(hexVal(s[i + 2]) * 16 + hexVal(s[i + 3]));
                        adv(4);
                        continue;
                    }
                    if (e == '"' || e == '\\') { v += e; adv(2); continue; }
                    diags.error({line, col}, "unknown escape in string");
                    adv(2);
                    continue;
                }
                v += d;
                adv();
            }
            if (!closed) diags.error(t.loc, "unterminated string");
            t.kind = Tok::String;
            t.text = v;
        } else {
            static const char *two[] = {"+=", "<<", ">>", "..", "|>", "->", "=>", "==", "!=", "<=", ">="};
            t.kind = Tok::Punct;
            bool matched = false;
            for (const char *p : two) {
                if (s.compare(i, 2, p) == 0) { t.text = p; adv(2); matched = true; break; }
            }
            if (!matched) {
                if (std::string("()[]{},;:@=+-*/%&|^~!<>").find(c) == std::string::npos) {
                    diags.error(t.loc, std::string("unexpected character '") + c + "'");
                    adv();
                    continue;
                }
                t.text = std::string(1, c);
                adv();
            }
        }
        out.push_back(std::move(t));
    }
    Token e;
    e.kind = Tok::End;
    e.loc = {line, col};
    e.nlBefore = nl;
    out.push_back(e);
    return out;
}

} // namespace srldsp
