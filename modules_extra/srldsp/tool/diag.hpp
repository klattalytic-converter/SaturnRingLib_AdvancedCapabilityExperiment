// Diagnostics shared by every stage of srldspc.
#pragma once
#include <string>
#include <vector>
#include <cstdio>

namespace srldsp {

struct Loc {
    int line = 0;
    int col = 0;
};

struct Diag {
    bool error;
    Loc loc;
    std::string msg;
};

class Diags {
public:
    explicit Diags(std::string file) : file_(std::move(file)) {}
    void error(Loc l, std::string m) { list_.push_back({true, l, std::move(m)}); ++errors_; }
    void warn(Loc l, std::string m) { list_.push_back({false, l, std::move(m)}); ++warnings_; }
    int errors() const { return errors_; }
    int warnings() const { return warnings_; }
    const std::string &file() const { return file_; }
    const std::vector<Diag> &all() const { return list_; }
    void print(FILE *out, bool showWarnings) const
    {
        for (const Diag &d : list_) {
            if (!d.error && !showWarnings)
                continue;
            std::fprintf(out, "%s:%d:%d: %s: %s\n", file_.c_str(), d.loc.line, d.loc.col,
                         d.error ? "error" : "warning", d.msg.c_str());
        }
    }

private:
    std::string file_;
    std::vector<Diag> list_;
    int errors_ = 0;
    int warnings_ = 0;
};

} // namespace srldsp
