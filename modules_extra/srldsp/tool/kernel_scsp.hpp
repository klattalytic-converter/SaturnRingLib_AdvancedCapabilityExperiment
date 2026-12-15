// SCSP stream kernels: sums of coefficient * input terms, scheduled as lanes for avr.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "diag.hpp"
#include "scsp.hpp"

namespace srldsp::scsp {

struct KernelUniform {
    std::string name;
    bool shared = false;
    int count = 1;            // elements, row-major
    int slot = 0;             // first element, in the per-lane or the shared COEF area
    std::vector<int> dims;
};

struct KernelArray {
    std::string name;
    int count = 1;            // 1 for a scalar
    bool scalar = true;
    int first = 0;            // first element index among all inputs (or all outputs)
};

struct Kernel {
    std::string name;
    std::vector<KernelArray> ins, outs;
    int nIn = 0, nOut = 0;
    std::vector<KernelUniform> uniforms;
    int coefPerLane = 0, coefShared = 0;
    std::vector<int16_t> sharedCoef;
    std::vector<uint64_t> lane;      // laneSteps words, canonical slot numbers
    int laneSteps = 0;
    int terms = 0;                   // MAC steps per lane
    int nofl = 8;
    // for the listing
    std::vector<std::string> laneText;
};

// Parses an .sdsp file that holds one `kernel`.
bool parseKernel(const std::string &src, const Defines &defs, const Options &opt, Diags &diags, Kernel &out);

// True if the source declares a kernel (so main picks this path and not the steps parser).
bool isKernelSource(const std::string &src);

// Resource table and lane counts, as text.
std::string kernelReport(const Kernel &k);

std::string kernelListing(const Kernel &k);
std::string kernelHeader(const Kernel &k, const std::string &fileName);

// Lane counts for the kernel's own resources (no effect beside it): the largest n that fits and what stops n + 1.
int kernelMaxLanes(const Kernel &k, std::string *limiting = nullptr);

} // namespace srldsp::scsp
