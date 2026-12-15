// Runs an SCSP program on the host DSP model (the same model avr's tests use).
#pragma once
#include <string>
#include <vector>
#include "scsp.hpp"
#include "wav.hpp"

namespace srldsp::scsp {

struct RunOptions {
    int inputs = 2;            // WAV channels go to MIXS[0..inputs-1]
    int outputs = 2;           // EFREG[0..outputs-1] go to the output WAV channels
    double tailSeconds = 1.0;  // silence appended after the input, so reverb tails are heard
    int impulse = 0;           // if 1, ignore the input and use a single full-scale impulse
    int seconds = 1;           // length of the generated input when there is none
    uint32_t ringBase = 0;     // RBP, in 4K-word units
};

bool run(const Program &p, const Options &opt, const RunOptions &ro, const Wav &in, Wav &out, std::string &err);

} // namespace srldsp::scsp
