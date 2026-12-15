// SCSP DSP target: program model, `steps` parser, encoder/decoder, checker, EXB image reader/writer.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "diag.hpp"

namespace srldsp::scsp {

constexpr int kSteps = 128;
constexpr int kCoef = 64;
constexpr int kMadrs = 32;
constexpr int kMems = 32;
constexpr int kTemp = 128;
constexpr int kEfreg = 16;
constexpr int kExbBytes = 1344;
constexpr int kExbHeader = 64;

// Everything the target decides in one place. The avr probe tells us which NOFL bit the hardware uses.
struct Options {
    int noflBit = 8;                 // MPRO bit of NOFL: 8 (Mednafen, Yabause, libavr) or 15 (MAME)
    unsigned unusedMask() const;     // MPRO bits no field uses
};

// One MPRO word, field by field.
struct Fields {
    unsigned tra = 0, twa = 0, ysel = 0, ira = 0, iwa = 0, ewa = 0, shift = 0, coef = 0, masa = 0;
    bool twt = false, xsel = false, iwt = false, table = false, mwt = false, mrd = false, ewt = false;
    bool adrl = false, frcl = false, yrl = false, negb = false, zero = false, bsel = false;
    bool nofl = false, adreb = false, nxadr = false;
};

uint64_t encode(const Fields &f, const Options &o);
Fields decode(uint64_t w, const Options &o);

struct Program {
    std::string name;                // EXB header text, up to 32 bytes
    int rbl = 0;                     // ring size code, 8K << rbl words
    bool ringSet = false;
    int16_t coef[kCoef] = {};
    uint16_t madrs[kMadrs] = {};
    uint8_t hdrExtra[kExbHeader] = {};   // header bytes 33..63, normally zero
    uint64_t word[kSteps] = {};
    bool used[kSteps] = {};
    bool raw[kSteps] = {};
    Loc loc[kSteps];
};

using Defines = std::map<std::string, double>;

// Parses an .sdsp file. Returns false if there were errors (details in diags).
bool parse(const std::string &src, const Defines &defs, const Options &opt, Diags &diags, Program &out);

// Semantic checks on the finished words (so an EXB image can be checked too).
void check(const Program &p, const Options &opt, Diags &diags);

// Canonical source text of one step, or "raw 0x..." when no field list reproduces the word exactly.
std::string stepText(uint64_t word, int stepNo, const Options &opt, bool *wasRaw = nullptr);

// A complete .sdsp file for the program.
std::string disassemble(const Program &p, const Options &opt, const std::string &comment, int *rawSteps = nullptr);

// Listing with step numbers, words and text.
std::string listing(const Program &p, const Options &opt);

std::vector<uint8_t> toExb(const Program &p);
bool fromExb(const uint8_t *data, size_t size, Program &p, std::string &err);

std::string coefComment(int16_t raw);

} // namespace srldsp::scsp
