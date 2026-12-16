// srldspc: compiler and tools for srldsp programs.
//   srldspc check  FILE            parse and check an .sdsp source or an .exb image
//   srldspc build  FILE -o DIR     write NAME.exb, NAME.lst and NAME.sdsp.h
//   srldspc disasm FILE.exb        print an .sdsp source for an EXB image
//   srldspc run    FILE            run on the host DSP model (WAV in, WAV out)
//   srldspc report FILE.sdsp       resources and lane counts of a kernel
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "kernel_scsp.hpp"
#include "run_scsp.hpp"
#include "scu_cli.hpp"
#include "scsp.hpp"
#include "wav.hpp"

using namespace srldsp;

namespace {

struct Cli {
    std::string cmd, file, output, inWav;   // output: -o or --out, meaning depends on the command
    scsp::Defines defs;
    scsp::Options opt;
    scsp::RunOptions run;
    bool quiet = false;
    bool haveTail = false;
    ScuArgs scu;               // options of the SCU dialect (.udsp, .asm)
};

void usage(FILE *f)
{
    std::fputs(
        "srldspc - srldsp compiler\n"
        "  srldspc check  FILE.sdsp|FILE.exb\n"
        "  srldspc build  FILE.sdsp -o DIR        writes NAME.exb, NAME.lst, NAME.sdsp.h\n"
        "  srldspc disasm FILE.exb [-o FILE.sdsp]\n"
        "  srldspc run    FILE.sdsp|FILE.exb [--in in.wav] [--out out.wav] [--impulse] [--tail SECONDS]\n"
        "  srldspc report FILE.sdsp               resources and lane counts of a kernel\n"
        "SCSP source (.sdsp): name \"x\", ring 16k, hdr[n] = v, const N = e, coef NAME [@ n] = v, madrs NAME [@ n] = v,\n"
        "  steps { @N fields | fields | raw WORD | nop N | align odd }. One line per step; ';' also ends one.\n"
        "  asm { } is SCU code: it belongs in a .udsp file.\n"
        "SCU dialect: FILE.udsp or FILE.asm (scu-dsp-asm source), and FILE.bin for disasm\n"
        "  srldspc check|report|build|run FILE.udsp      build writes NAME.bin, NAME.lst, NAME.udsp.h\n"
        "  run options: --mem BASE[:BYTES] (default 0x06000000:0x100000)  --load ADDR:FILE  --dump ADDR:BYTES:FILE  --ram BANK:START:COUNT  --max N\n"
        "options: -D NAME=VALUE   set a constant; it overrides a source const\n"
        "         --nofl-bit 8|15 NOFL bit of the MPRO word (default 8)\n"
        "         -q              hide warnings\n",
        f);
}

bool readFile(const std::string &path, std::string &out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool writeFile(const std::string &path, const void *data, size_t n)
{
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write((const char *)data, (std::streamsize)n);
    return (bool)f;
}

std::string baseName(const std::string &path)
{
    size_t s = path.find_last_of("/\\");
    return s == std::string::npos ? path : path.substr(s + 1);
}

std::string stem(const std::string &path)
{
    std::string b = baseName(path);
    size_t d = b.find_last_of('.');
    return d == std::string::npos ? b : b.substr(0, d);
}

bool endsWith(const std::string &s, const char *suf)
{
    size_t n = std::strlen(suf);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++)
        if (std::tolower((unsigned char)s[s.size() - n + i]) != suf[i]) return false;
    return true;
}

bool parseCli(int argc, char **argv, Cli &c)
{
    if (argc < 2) return false;
    c.cmd = argv[1];
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        auto need = [&](const char *what) -> const char * {
            if (i + 1 >= argc) { std::fprintf(stderr, "srldspc: %s needs a value\n", what); return nullptr; }
            return argv[++i];
        };
        if (a == "-o") {
            const char *v = need("-o");
            if (!v) return false;
            c.output = v;
        } else if (a == "-D") {
            const char *v = need("-D");
            if (!v) return false;
            std::string s = v;
            size_t eq = s.find('=');
            c.defs[s.substr(0, eq)] = eq == std::string::npos ? 1.0 : std::strtod(s.c_str() + eq + 1, nullptr);
        } else if (a.rfind("-D", 0) == 0 && a.size() > 2) {
            std::string s = a.substr(2);
            size_t eq = s.find('=');
            c.defs[s.substr(0, eq)] = eq == std::string::npos ? 1.0 : std::strtod(s.c_str() + eq + 1, nullptr);
        } else if (a == "--nofl-bit") {
            const char *v = need("--nofl-bit");
            if (!v) return false;
            c.opt.noflBit = std::atoi(v);
            if (c.opt.noflBit != 8 && c.opt.noflBit != 15) {
                std::fprintf(stderr, "srldspc: --nofl-bit must be 8 or 15\n");
                return false;
            }
        } else if (a == "--in") {
            const char *v = need("--in");
            if (!v) return false;
            c.inWav = v;
        } else if (a == "--out") {
            const char *v = need("--out");
            if (!v) return false;
            c.output = v;
        } else if (a == "--tail") {
            const char *v = need("--tail");
            if (!v) return false;
            c.run.tailSeconds = std::atof(v);
            c.haveTail = true;
        } else if (a == "--impulse") {
            c.run.impulse = 1;
        } else if (a == "--load") {
            const char *v = need("--load");
            if (!v) return false;
            c.scu.loads.push_back(v);
        } else if (a == "--dump") {
            const char *v = need("--dump");
            if (!v) return false;
            c.scu.dumps.push_back(v);
        } else if (a == "--ram") {
            const char *v = need("--ram");
            if (!v) return false;
            c.scu.rams.push_back(v);
        } else if (a == "--mem") {
            const char *v = need("--mem");
            if (!v) return false;
            std::string m = v;
            size_t col = m.find(':');
            c.scu.memBase = (uint32_t)std::strtoul(m.substr(0, col).c_str(), nullptr, 0);
            if (col != std::string::npos) c.scu.memSize = (uint32_t)std::strtoul(m.c_str() + col + 1, nullptr, 0);
        } else if (a == "--max") {
            const char *v = need("--max");
            if (!v) return false;
            c.scu.maxSteps = std::strtoull(v, nullptr, 0);
        } else if (a == "-q") {
            c.quiet = true;
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "srldspc: unknown option %s\n", a.c_str());
            return false;
        } else if (c.file.empty()) {
            c.file = a;
        } else {
            std::fprintf(stderr, "srldspc: more than one input file\n");
            return false;
        }
    }
    return true;
}

// Loads .sdsp (parse + check) or .exb (read + check). Returns false on errors.
bool load(const Cli &c, scsp::Program &p)
{
    Diags diags(c.file);
    if (endsWith(c.file, ".exb")) {
        std::string raw;
        if (!readFile(c.file, raw)) { std::fprintf(stderr, "srldspc: cannot read %s\n", c.file.c_str()); return false; }
        std::string err;
        if (!scsp::fromExb((const uint8_t *)raw.data(), raw.size(), p, err)) {
            std::fprintf(stderr, "%s: %s\n", c.file.c_str(), err.c_str());
            return false;
        }
        if (p.name.empty()) p.name = baseName(c.file);
    } else {
        std::string src;
        if (!readFile(c.file, src)) { std::fprintf(stderr, "srldspc: cannot read %s\n", c.file.c_str()); return false; }
        scsp::parse(src, c.defs, c.opt, diags, p);
        if (p.name.empty()) p.name = stem(c.file) + ".EXB";
    }
    if (!diags.errors()) scsp::check(p, c.opt, diags);
    diags.print(stderr, !c.quiet);
    return diags.errors() == 0;
}

std::string ident(const std::string &s)
{
    std::string o;
    for (char ch : s) o += std::isalnum((unsigned char)ch) ? (char)std::toupper((unsigned char)ch) : '_';
    if (o.empty() || std::isdigit((unsigned char)o[0])) o = "_" + o;
    return o;
}

std::string headerFor(const scsp::Program &p, const std::string &fileName, const std::vector<uint8_t> &exb)
{
    std::string id = ident(stem(fileName));
    int steps = 0;
    for (int i = 0; i < scsp::kSteps; i++)
        if (p.word[i]) steps = i + 1;
    char buf[256];
    std::string h;
    h += "// Generated by srldspc from " + baseName(fileName) + ". Do not edit.\n";
    h += "#ifndef SRLDSP_" + id + "_H\n#define SRLDSP_" + id + "_H\n\n#include <srldsp/srldsp.h>\n\n";
    std::snprintf(buf, sizeof buf, "#define SRLDSP_%s_STEPS %d\n\n", id.c_str(), steps);
    h += buf;
    h += "// EXB image for avrEffectFromExb() or calypone's load_dsp_effect().\n";
    h += "static const unsigned char SRLDSP_" + id + "_DATA[" + std::to_string(exb.size()) + "] = {";
    for (size_t i = 0; i < exb.size(); i++) {
        if (i % 16 == 0) h += "\n    ";
        std::snprintf(buf, sizeof buf, "0x%02X,", exb[i]);
        h += buf;
        h += (i % 16 == 15) ? "" : " ";
    }
    h += "\n};\n\n";
    h += "static const SrlDspImage SRLDSP_" + id + " = { \"" + stem(fileName) + "\", SRLDSP_TARGET_SCSP, " +
         std::to_string(exb.size()) + ", SRLDSP_" + id + "_DATA };\n\n#endif\n";
    return h;
}

// A kernel source: check, build and report take it; the other commands do not.
bool kernelFile(const Cli &c, std::string &src)
{
    if (endsWith(c.file, ".exb") || !readFile(c.file, src)) return false;
    return scsp::isKernelSource(src);
}

int cmdKernel(const Cli &c, const std::string &src)
{
    Diags diags(c.file);
    scsp::Kernel k;
    scsp::parseKernel(src, c.defs, c.opt, diags, k);
    diags.print(stderr, !c.quiet);
    if (diags.errors()) return 1;
    if (scsp::kernelMaxLanes(k) == 0) {
        std::fprintf(stderr, "%s: the kernel does not fit the DSP even with one lane\n%s", c.file.c_str(), scsp::kernelReport(k).c_str());
        return 1;
    }
    if (c.cmd == "report") {
        std::fputs(scsp::kernelReport(k).c_str(), stdout);
    } else if (c.cmd == "check") {
        std::printf("%s: ok, kernel %s, %d steps per lane, up to %d lanes\n", c.file.c_str(), k.name.c_str(), k.laneSteps,
                    scsp::kernelMaxLanes(k));
    } else if (c.cmd == "build") {
        std::string dir = c.output.empty() ? "." : c.output;
        std::string lst = scsp::kernelListing(k), hdr = scsp::kernelHeader(k, baseName(c.file));
        if (!writeFile(dir + "/" + stem(c.file) + ".lst", lst.data(), lst.size()) ||
            !writeFile(dir + "/" + baseName(c.file) + ".h", hdr.data(), hdr.size())) {
            std::fprintf(stderr, "srldspc: cannot write into %s\n", dir.c_str());
            return 1;
        }
    } else {
        std::fprintf(stderr, "srldspc: %s does not take a kernel yet\n", c.cmd.c_str());
        return 1;
    }
    return 0;
}

int cmdCheck(const Cli &c)
{
    scsp::Program p;
    if (!load(c, p)) return 1;
    int steps = 0;
    for (int i = 0; i < scsp::kSteps; i++)
        if (p.word[i]) steps = i + 1;
    std::printf("%s: ok, %d of %d steps\n", c.file.c_str(), steps, scsp::kSteps);
    return 0;
}

int cmdBuild(const Cli &c)
{
    if (endsWith(c.file, ".exb")) { std::fprintf(stderr, "srldspc: build takes an .sdsp source (use check or run for .exb)\n"); return 1; }
    scsp::Program p;
    if (!load(c, p)) return 1;
    std::vector<uint8_t> exb = scsp::toExb(p);
    std::string dir = c.output.empty() ? "." : c.output;
    std::string base = dir + "/" + stem(c.file);
    std::string lst = scsp::listing(p, c.opt);
    std::string hdr = headerFor(p, c.file, exb);
    if (!writeFile(base + ".exb", exb.data(), exb.size()) || !writeFile(base + ".lst", lst.data(), lst.size()) ||
        !writeFile(dir + "/" + baseName(c.file) + ".h", hdr.data(), hdr.size())) {
        std::fprintf(stderr, "srldspc: cannot write into %s\n", dir.c_str());
        return 1;
    }
    return 0;
}

int cmdDisasm(const Cli &c)
{
    if (!endsWith(c.file, ".exb")) { std::fprintf(stderr, "srldspc: disasm reads an .exb image\n"); return 1; }
    scsp::Program p;
    std::string raw;
    if (!readFile(c.file, raw)) { std::fprintf(stderr, "srldspc: cannot read %s\n", c.file.c_str()); return 1; }
    std::string err;
    if (!scsp::fromExb((const uint8_t *)raw.data(), raw.size(), p, err)) {
        std::fprintf(stderr, "%s: %s\n", c.file.c_str(), err.c_str());
        return 1;
    }
    int raws = 0;
    std::string text = scsp::disassemble(p, c.opt, "Disassembled from " + baseName(c.file) + " by srldspc", &raws);
    if (raws) std::fprintf(stderr, "%s: %d step(s) have no field form and are written as raw\n", c.file.c_str(), raws);
    if (c.output.empty()) {
        std::fwrite(text.data(), 1, text.size(), stdout);
    } else if (!writeFile(c.output, text.data(), text.size())) {
        std::fprintf(stderr, "srldspc: cannot write %s\n", c.output.c_str());
        return 1;
    }
    return 0;
}

int cmdRun(const Cli &c0)
{
    Cli c = c0;
    scsp::Program p;
    if (!load(c, p)) return 1;
    Wav in, out;
    std::string err;
    if (!c.inWav.empty() && !c.run.impulse) {
        if (!readWav(c.inWav, in, err)) { std::fprintf(stderr, "srldspc: %s\n", err.c_str()); return 1; }
    } else {
        in.rate = 44100;
        in.channels = 1;
        in.data.assign((size_t)in.rate * (size_t)c.run.seconds, 0);
        in.data[0] = 32767;
        if (!c.haveTail) c.run.tailSeconds = 0;
    }
    if (!scsp::run(p, c.opt, c.run, in, out, err)) { std::fprintf(stderr, "srldspc: %s\n", err.c_str()); return 1; }
    std::string outPath = c.output.empty() ? stem(c.file) + ".out.wav" : c.output;
    if (!writeWav(outPath, out, err)) { std::fprintf(stderr, "srldspc: %s\n", err.c_str()); return 1; }
    std::printf("%s: %zu frames, %d channels written\n", outPath.c_str(), out.frames(), out.channels);
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    Cli c;
    if (!parseCli(argc, argv, c)) { usage(stderr); return 2; }
    if (c.cmd == "help" || c.cmd == "-h" || c.cmd == "--help") { usage(stdout); return 0; }
    if (c.file.empty()) { usage(stderr); return 2; }
    if (isScuFile(c.file) || (c.cmd == "disasm" && endsWith(c.file, ".bin"))) {
        c.scu.cmd = c.cmd; c.scu.file = c.file; c.scu.output = c.output; c.scu.quiet = c.quiet;
        for (auto &d : c.defs) c.scu.defs[d.first] = d.second;
        return scuMain(c.scu);
    }
    std::string src;
    if ((c.cmd == "check" || c.cmd == "build" || c.cmd == "report" || c.cmd == "run" || c.cmd == "disasm") && kernelFile(c, src))
        return cmdKernel(c, src);
    if (c.cmd == "report") { std::fprintf(stderr, "srldspc: report reads an .sdsp file with a kernel\n"); return 1; }
    if (c.cmd == "check") return cmdCheck(c);
    if (c.cmd == "build") return cmdBuild(c);
    if (c.cmd == "disasm") return cmdDisasm(c);
    if (c.cmd == "run") return cmdRun(c);
    usage(stderr);
    return 2;
}
