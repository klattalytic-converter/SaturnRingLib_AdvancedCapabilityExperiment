// Lexer for srldsp source (shared by both dialects).
#pragma once
#include <string>
#include <vector>
#include "diag.hpp"

namespace srldsp {

enum class Tok { End, Ident, Int, Real, String, Punct };

struct Token {
    Tok kind = Tok::End;
    std::string text;      // identifier, punctuation, or decoded string
    long long ival = 0;
    double rval = 0;
    Loc loc;
    bool nlBefore = false; // a newline (or a comment line) lies between the previous token and this one
};

// Punctuation tokens: ( ) [ ] { } , ; : @ = + - * / % & | ^ ~ ! < > += << >> .. |> -> => == != <= >=
std::vector<Token> lex(const std::string &src, Diags &diags);

} // namespace srldsp
