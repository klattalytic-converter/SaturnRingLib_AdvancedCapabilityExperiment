#include "scspdsp_sim.h"
#include <string.h>

static int32_t sext(int32_t v, int bits)
{
    int s = 32 - bits;
    return (int32_t)((uint32_t)v << s) >> s;
}

static int32_t clampi(int64_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : (int32_t)v;
}

static uint16_t pack(int32_t val)
{
    int sign = (val >> 23) & 1;
    uint32_t temp = ((uint32_t)val ^ ((uint32_t)val << 1)) & 0xFFFFFF;
    int exponent = 0;
    for (int k = 0; k < 12; k++) {
        if (temp & 0x800000)
            break;
        temp <<= 1;
        exponent++;
    }
    if (exponent < 12)
        val = (int32_t)(((uint32_t)val << exponent) & 0x3FFFFF);
    else
        val = (int32_t)((uint32_t)val << 11);
    val >>= 11;
    val &= 0x7FF;
    val |= sign << 15;
    val |= exponent << 11;
    return (uint16_t)val;
}

static int32_t unpack(uint16_t val)
{
    int sign = (val >> 15) & 1;
    int exponent = (val >> 11) & 0xF;
    int mantissa = val & 0x7FF;
    int32_t uval = mantissa << 11;
    if (exponent > 11) {
        exponent = 11;
        uval |= sign << 22;
    } else {
        uval |= (sign ^ 1) << 22;
    }
    uval |= sign << 23;
    uval = (int32_t)((uint32_t)uval << 8);
    uval >>= 8;
    uval >>= exponent;
    return uval;
}

void scspdsp_init(ScspDsp *d, uint16_t *ram, size_t ram_words)
{
    memset(d, 0, sizeof *d);
    d->ram = ram;
    d->ram_words = ram_words;
    d->nofl_bit = SIM_NOFL_BIT_AVR;
    d->persist_regs = 1;
}

void scspdsp_set_step(ScspDsp *d, int step, uint64_t w)
{
    for (int i = 0; i < 4; i++)
        d->mpro[step * 4 + i] = (uint16_t)(w >> (48 - 16 * i));
}

void scspdsp_clear_efreg(ScspDsp *d)
{
    memset(d->efreg, 0, sizeof d->efreg);
}

static uint16_t ram_read(ScspDsp *d, uint32_t word)
{
    return word < d->ram_words ? d->ram[word] : 0;
}

static void ram_write(ScspDsp *d, uint32_t word, uint16_t v)
{
    if (word < d->ram_words)
        d->ram[word] = v;
}

uint16_t scspdsp_pack(int32_t value24)
{
    return pack(value24);
}

int32_t scspdsp_unpack(uint16_t packed)
{
    return unpack(packed);
}

void scspdsp_step_sample(ScspDsp *d)
{
    int32_t rbl_words = 8192 << ((d->rbc >> 7) & 3);
    uint32_t rbp = d->rbc & 0x3F;
    int32_t acc = 0, memval = 0, frc = 0, yreg = 0;
    uint32_t adrs = 0;
    if (d->persist_regs) {
        acc = d->acc; memval = d->memval; frc = d->frc_reg; yreg = d->y_reg; adrs = d->adrs_reg;
    }
    d->mem_reads = d->mem_writes = 0;
    memset(d->efreg, 0, sizeof d->efreg);     // EFREG is cleared at the start of every sample, as in MAME

    for (int step = 0; step < SIM_STEPS; step++) {
        if (d->pre_step)
            d->pre_step(d->hook_ctx, d, step);
        const uint16_t *ip = &d->mpro[step * 4];
        uint32_t tra   = (ip[0] >> 8) & 0x7f, twt = (ip[0] >> 7) & 1, twa = ip[0] & 0x7f;
        uint32_t xsel  = (ip[1] >> 15) & 1, ysel = (ip[1] >> 13) & 3, ira = (ip[1] >> 6) & 0x3f;
        uint32_t iwt   = (ip[1] >> 5) & 1, iwa = ip[1] & 0x1f;
        uint32_t table = (ip[2] >> 15) & 1, mwt = (ip[2] >> 14) & 1, mrd = (ip[2] >> 13) & 1;
        uint32_t ewt   = (ip[2] >> 12) & 1, ewa = (ip[2] >> 8) & 15, adrl = (ip[2] >> 7) & 1;
        uint32_t frcl  = (ip[2] >> 6) & 1, shift = (ip[2] >> 4) & 3, yrl = (ip[2] >> 3) & 1;
        uint32_t negb  = (ip[2] >> 2) & 1, zero = (ip[2] >> 1) & 1, bsel = ip[2] & 1;
        uint32_t nofl  = (ip[3] >> d->nofl_bit) & 1;
        uint32_t coef  = (ip[3] >> 9) & 0x3f;
        uint32_t masa  = (ip[3] >> 2) & 0x1f, adreb = (ip[3] >> 1) & 1, nxadr = ip[3] & 1;

        int32_t inputs;
        if (ira <= 0x1f)
            inputs = d->mems[ira];
        else if (ira <= 0x2f)
            inputs = d->mixs[ira - 0x20] * 16;
        else if (ira <= 0x31)
            inputs = d->exts[ira - 0x30] * 256;
        else
            return;
        inputs = sext(inputs, 24);

        if (iwt) {
            d->mems[iwa] = memval;
            if (ira == iwa)
                inputs = sext(memval, 24);
        }

        int32_t tval = sext(d->temp[(tra + d->dec) & 0x7f], 24);
        int32_t b;
        if (!zero) {
            b = bsel ? acc : tval;
            if (negb)
                b = -b;
        } else {
            b = 0;
        }
        int32_t x = xsel ? inputs : tval;

        int32_t y = 0;
        if (ysel == 0)      y = frc;
        else if (ysel == 1) y = d->coef[coef] >> 3;
        else if (ysel == 2) y = (yreg >> 11) & 0x1fff;
        else                y = (yreg >> 4) & 0x0fff;

        if (yrl)
            yreg = inputs;

        int32_t shifted;
        if (shift == 0)      shifted = clampi(acc, -0x800000, 0x7fffff);
        else if (shift == 1) shifted = clampi((int64_t)acc * 2, -0x800000, 0x7fffff);
        else if (shift == 2) shifted = sext(acc * 2, 24);
        else                 shifted = sext(acc, 24);

        y = sext(y, 13);
        int64_t v = ((int64_t)x * (int64_t)y) >> 12;
        acc = (int32_t)(v + b);

        if (twt)
            d->temp[(twa + d->dec) & 0x7f] = shifted;

        if (frcl)
            frc = (shift == 3) ? (shifted & 0x0fff) : ((shifted >> 11) & 0x1fff);

        if (mrd || mwt) {
            uint32_t addr = d->madrs[masa];
            if (!table)
                addr += (uint32_t)d->dec;
            if (adreb)
                addr += adrs & 0x0fff;
            if (nxadr)
                addr++;
            if (!table)
                addr &= (uint32_t)(rbl_words - 1);
            else
                addr &= 0xffff;
            addr += rbp << 12;
            if (mrd && (step & 1)) {
                memval = nofl ? (int32_t)((uint32_t)ram_read(d, addr) << 8) : unpack(ram_read(d, addr));
                d->mem_reads++;
            }
            if (mwt && (step & 1)) {
                ram_write(d, addr, nofl ? (uint16_t)(shifted >> 8) : pack(shifted));
                d->mem_writes++;
            }
        }

        if (adrl)
            adrs = (shift == 3) ? (uint32_t)((shifted >> 12) & 0xfff) : (uint32_t)inputs >> 16;

        if (ewt)
            d->efreg[ewa] += shifted >> 8;
    }
    d->acc = acc; d->memval = memval; d->frc_reg = frc; d->y_reg = yreg; d->adrs_reg = adrs;
    d->dec--;
    memset(d->mixs, 0, sizeof d->mixs);
}
