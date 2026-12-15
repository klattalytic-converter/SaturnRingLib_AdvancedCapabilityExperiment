#include "run_scsp.hpp"
#include <algorithm>
#include <cstring>

extern "C" {
#include "scspdsp_sim.h"
}

namespace srldsp::scsp {

bool run(const Program &p, const Options &opt, const RunOptions &ro, const Wav &in, Wav &out, std::string &err)
{
    const size_t ramWords = 1u << 20;
    std::vector<uint16_t> ram(ramWords, 0);
    ScspDsp *d = new ScspDsp();
    scspdsp_init(d, ram.data(), ramWords);
    d->nofl_bit = opt.noflBit;
    d->persist_regs = 0;                  // MAME's behaviour: the same one a real program can rely on
    for (int i = 0; i < kSteps; i++) scspdsp_set_step(d, i, p.word[i]);
    for (int i = 0; i < kCoef; i++) d->coef[i] = p.coef[i];
    for (int i = 0; i < kMadrs; i++) d->madrs[i] = p.madrs[i];
    d->rbc = (uint16_t)((p.rbl << 7) | (ro.ringBase & 0x3F));

    // A zero word in the 16-bit float format unpacks to +0.5 of full scale, not to silence, so a ring that is read
    // in that format starts filled with PACK(0). A program whose memory operations all use NOFL starts with zeros.
    bool floatRing = false;
    for (int i = 0; i < kSteps; i++) {
        Fields f = decode(p.word[i], opt);
        if ((f.mrd || f.mwt) && !f.nofl) floatRing = true;
    }
    if (floatRing) std::fill(ram.begin(), ram.end(), scspdsp_pack(0));

    int ins = std::min(ro.inputs, 16);
    int outs = std::min(ro.outputs, 16);
    size_t inFrames = in.frames();
    size_t tail = (size_t)(ro.tailSeconds * in.rate);
    size_t total = inFrames + tail;
    if (total == 0) { err = "nothing to run: the input is empty"; delete d; return false; }

    out.rate = in.rate;
    out.channels = outs;
    out.data.assign(total * (size_t)outs, 0);
    for (size_t n = 0; n < total; n++) {
        if (n < inFrames) {
            for (int c = 0; c < ins; c++) {
                int src = c < in.channels ? c : in.channels - 1;
                d->mixs[c] = (int32_t)in.data[n * (size_t)in.channels + (size_t)src] * 16;
            }
        }
        scspdsp_step_sample(d);
        for (int c = 0; c < outs; c++) {
            int32_t v = d->efreg[c];
            v = std::max(-32768, std::min(32767, v));
            out.data[n * (size_t)outs + (size_t)c] = (int16_t)v;
        }
    }
    delete d;
    return true;
}

} // namespace srldsp::scsp
