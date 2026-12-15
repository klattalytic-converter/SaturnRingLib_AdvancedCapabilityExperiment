#include "scu_asm.hpp"
#include <exception>
#include <iostream>
#include <sstream>
#include <string_view>

#include "ast_emitter.hpp"
#include "ast_resolver.hpp"
#include "error.hpp"
#include "lexer.hpp"
#include "parser.hpp"

namespace dsp {
bool had_error = false;
}

namespace srldsp {

bool scuAssemble(const std::string &source, std::vector<uint32_t> &words, std::string &errors, std::vector<int> *lines)
{
    dsp::had_error = false;
    words.clear();
    if (lines) lines->clear();
    std::ostringstream err;
    std::streambuf *oldCerr = std::cerr.rdbuf(err.rdbuf());
    try {
        std::string_view buf(source);
        dsp::lexer_t lexer(buf);
        std::vector<dsp::token_t> tokens = lexer.lex_tokens();
        dsp::parser_t pass1(tokens);
        dsp::parser_t pass2(tokens);
        dsp::ast::pc_t pc;
        dsp::ast::variables_t variables;
        dsp::ast::resolver_t resolver(pc, variables);
        while (auto stmt = pass1.statement())
            (*stmt)->accept(&resolver);
        dsp::ast::emitter_t emitter(variables);
        for (;;) {
            const int first = pass2.current_ix;
            auto stmt = pass2.statement();
            if (!stmt)
                break;
            uint32_t w = (*stmt)->accept(&emitter);
            if (w != 0xffffffffu) {
                words.push_back(w);
                if (lines)
                    lines->push_back(first < int(pass2.tokens.size()) ? pass2.tokens[first].pos.line : 0);
            }
        }
    } catch (const std::exception &e) {
        err << "error: " << e.what() << "\n";
        dsp::had_error = true;
    } catch (...) {
        if (!dsp::had_error)
            err << "error: assembler failed\n";
        dsp::had_error = true;
    }
    std::cerr.rdbuf(oldCerr);
    errors = err.str();
    return !dsp::had_error;
}

} // namespace srldsp
