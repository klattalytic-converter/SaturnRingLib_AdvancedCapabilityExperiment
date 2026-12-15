// AVR probe: checks, on the real SCSP DSP (or an emulator that models it), the three things the avr engine 2
// design could not settle from MAME's source alone. It prints a short report and stops. Please send back the screen.
//
//  A  Which MPRO bit is NOFL: bit 8 (libavr) or bit 15 (MAME)? NOFL = raw 16-bit sound RAM words, else 16-bit float.
//  B  Does a TABLE address wrap at 64K words from RBP, and is it left alone by RBL?
//  C  Engine 2 end to end: batches of vertices checked against the CPU, and how often the start write is lost.
#include <srl.hpp>
#include <libavr/avr.h>

extern "C" {
#include <libavr/avr_dsp_user.h>
}

using namespace SRL::Types;

namespace
{
    constexpr uint32_t SramBase = 0x25A00000;
    constexpr uint32_t RegBase  = 0x25B00000;
    constexpr uint32_t Window   = 0x5E000;                 // byte offset of the probe window, the same as the avr default
    constexpr uint32_t WinWord  = Window / 2;
    constexpr uint16_t Rbc      = static_cast<uint16_t>(WinWord >> 12);

    inline volatile uint16_t& Reg(uint32_t offset) { return *reinterpret_cast<volatile uint16_t*>(RegBase + offset); }
    inline volatile uint16_t& Win(uint32_t word) { return reinterpret_cast<volatile uint16_t*>(SramBase)[WinWord + word]; }
    inline volatile uint16_t& Beyond(uint32_t word) { return reinterpret_cast<volatile uint16_t*>(SramBase)[WinWord + 0x10000 + word]; }

    // MPRO field encoders (same layout as libavr's)
    constexpr uint64_t XSEL = 1ull << 47, IWT = 1ull << 37, TABLE = 1ull << 31, MWT = 1ull << 30, MRD = 1ull << 29;
    constexpr uint64_t ADRL = 1ull << 23, ZERO = 1ull << 17;
    constexpr uint64_t Ira(int v) { return static_cast<uint64_t>(v & 0x3F) << 38; }
    constexpr uint64_t Iwa(int v) { return static_cast<uint64_t>(v & 0x1F) << 32; }
    constexpr uint64_t Masa(int v) { return static_cast<uint64_t>(v & 0x1F) << 2; }
    constexpr uint64_t YselCoef = 1ull << 45;
    constexpr uint64_t Coef(int v) { return static_cast<uint64_t>(v & 0x3F) << 9; }
    constexpr uint64_t Adreb = 1ull << 1;

    void WriteMpro(const uint64_t* program, int steps)
    {
        volatile uint16_t* mpro = reinterpret_cast<volatile uint16_t*>(RegBase + 0x800);
        for (int i = 0; i < 128 * 4; i++) mpro[i] = 0;
        for (int i = 0; i < steps; i++)
        {
            mpro[i * 4 + 0] = static_cast<uint16_t>(program[i] >> 48);
            mpro[i * 4 + 1] = static_cast<uint16_t>(program[i] >> 32);
            mpro[i * 4 + 2] = static_cast<uint16_t>(program[i] >> 16);
            mpro[i * 4 + 3] = static_cast<uint16_t>(program[i]);
        }
    }

    void Wait()
    {
        for (int i = 0; i < 6; i++) SRL::Core::Synchronize();     // several frames: thousands of DSP samples
    }

    void Bring(uint16_t rbl)
    {
        Reg(0x400) |= 0x200;                                       // MEM4MB
        for (int i = 0; i < 128 * 4; i++) reinterpret_cast<volatile uint16_t*>(RegBase + 0x800)[i] = 0;
        Reg(0x402) = static_cast<uint16_t>((rbl << 7) | Rbc);
        for (int i = 0; i < 64; i++) reinterpret_cast<volatile uint16_t*>(RegBase + 0x700)[i] = 0;
        reinterpret_cast<volatile uint16_t*>(RegBase + 0x700)[0] = 0x7FF8;        // COEF 0 is about 1.0
    }

    // A: copy one word with MRD + MWT and the NOFL bit at 'bit'. Returns the value written.
    uint16_t ProbeNofl(int bit)
    {
        Bring(0);
        const uint64_t nofl = 1ull << bit;
        volatile uint16_t* madrs = reinterpret_cast<volatile uint16_t*>(RegBase + 0x780);
        for (int i = 0; i < 32; i++) madrs[i] = 0x100;
        madrs[0] = 0x100; madrs[1] = 0x101;
        Win(0x100) = 0x1235; Win(0x101) = 0;
        const uint64_t program[] = {
            0,
            MRD | TABLE | nofl | Masa(0),
            0,
            IWT | Iwa(1),
            XSEL | Ira(1) | YselCoef | Coef(0) | ZERO,
            MWT | TABLE | nofl | Masa(1),
        };
        WriteMpro(program, 6);
        Wait();
        const uint16_t out = Win(0x101);
        WriteMpro(program, 0);
        return out;
    }

    struct Table { uint16_t wrapped; uint16_t far; };

    // B: a TABLE read at madrs 0xFFFE with ADRS_REG 5 (word 3 of the window if the sum wraps at 64K words, word 3 past the
    // window end if it does not), and a TABLE read at word 0x2100, which is far beyond an 8K ring.
    Table ProbeTable(uint16_t rbl)
    {
        Bring(rbl);
        volatile uint16_t* madrs = reinterpret_cast<volatile uint16_t*>(RegBase + 0x780);
        for (int i = 0; i < 32; i++) madrs[i] = 0x100;
        madrs[0] = 0x300;      // holds 0x0500: INPUTS >> 16 is 5, which ADRL puts into ADRS_REG
        madrs[1] = 0xFFFE;     // + ADRS_REG 5
        madrs[2] = 0x310;      // output of the first read
        madrs[3] = 0x2100;
        madrs[4] = 0x311;      // output of the second read
        Win(0x300) = 0x0500; Win(0x310) = 0; Win(0x311) = 0;
        Win(3) = 0x1111; Beyond(3) = 0x2222; Win(0x2100) = 0x3333;
        const uint64_t nofl = 1ull << 8;
        const uint64_t program[] = {
            0,
            MRD | TABLE | nofl | Masa(0),
            0,
            IWT | Iwa(1),
            ADRL | Ira(1),
            MRD | TABLE | nofl | Masa(1) | Adreb,
            0,
            IWT | Iwa(2) | MRD | TABLE | nofl | Masa(3),
            XSEL | Ira(2) | YselCoef | Coef(0) | ZERO,
            MWT | TABLE | nofl | Masa(2) | IWT | Iwa(3),
            XSEL | Ira(3) | YselCoef | Coef(0) | ZERO,
            MWT | TABLE | nofl | Masa(4),
        };
        WriteMpro(program, static_cast<int>(sizeof program / sizeof program[0]));
        Wait();
        const Table t = { Win(0x310), Win(0x311) };
        WriteMpro(program, 0);
        return t;
    }
}

int main()
{
    SRL::Core::Initialize(HighColor::Colors::Black);
    SRL::Debug::Print(1, 1, "AVR probe");

    const uint16_t a8 = ProbeNofl(8), a15 = ProbeNofl(15);
    SRL::Debug::Print(1, 3, "A  copy 1235: bit8 %04X bit15 %04X", a8, a15);
    SRL::Debug::Print(1, 4, "   (1234/1235 = NOFL honoured)");

    const Table b0 = ProbeTable(0), b3 = ProbeTable(3);
    SRL::Debug::Print(1, 6, "B  FFFE+5: %04X (1111 wraps,", b0.wrapped);
    SRL::Debug::Print(1, 7, "   2222 no wrap, 0000 other)");
    SRL::Debug::Print(1, 8, "   far read %04X (3333 = ok)", b0.far);
    SRL::Debug::Print(1, 9, "   rbl3: %04X far %04X", b3.wrapped, b3.far);

    // C: engine 2 end to end
    avrInit();
    static int16_t outX[5 * 740], outY[5 * 740], outZ[5 * 740];
    static vertex_aos_t verts[5][735];
    static AvrBuffer buf;
    int lines = 11, failures = 0, batches = 0, timeouts = 0;
    const int sizes[3] = { 16, 100, 735 };
    for (int k = 0; k < 3; k++)
    {
        const int n = sizes[k];
        AvrBufferDesc desc = {};
        desc.nStreams = 5;
        desc.outXyz[0] = outX; desc.outXyz[1] = outY; desc.outXyz[2] = outZ;
        for (int s = 0; s < 5; s++) { desc.nVerts[s] = n; desc.outOffset[s] = s * n; }
        avrReset();
        if (avrCreateBuffer(&buf, &desc) != 0) { SRL::Debug::Print(1, lines++, "C  buffer %d failed", n); continue; }
        for (int s = 0; s < 5; s++)
        {
            for (int i = 0; i < n; i++)
            {
                verts[s][i].x = static_cast<int16_t>(((s * 977 + i * 53) % 2000) - 1000);
                verts[s][i].y = static_cast<int16_t>(((s * 331 + i * 29) % 2000) - 1000);
                verts[s][i].z = static_cast<int16_t>(((s * 123 + i * 71) % 2000) - 1000);
            }
            avrUploadStream(&buf, s, verts[s], n);
        }
        static int16_t m[5][12];
        const int16_t* mats[5];
        for (int s = 0; s < 5; s++)
        {
            for (int j = 0; j < 12; j++) m[s][j] = 0;
            m[s][0] = static_cast<int16_t>((s + 1) * 4096); m[s][5] = 0x4000; m[s][10] = 0x7FF8;
            m[s][11] = static_cast<int16_t>(16 * 128 * (s + 1));
            mats[s] = m[s];
        }
        int bad = 0;
        for (int rep = 0; rep < 100; rep++)
        {
            batches++;
            if (avrBegin(&buf, mats) != 0 || avrWait(&buf) != 0) { timeouts++; continue; }
            for (int s = 0; s < 5; s++)
                for (int i = 0; i < n; i += (n > 100 ? 7 : 1))
                {
                    const int ex = verts[s][i].x * (s + 1) / 8, ey = verts[s][i].y / 2, ez = verts[s][i].z + 16 * (s + 1);
                    const int dx = outX[s * n + i] - ex, dy = outY[s * n + i] - ey, dz = outZ[s * n + i] - ez;
                    if (dx > 2 || dx < -2 || dy > 2 || dy < -2 || dz > 2 || dz < -2) bad++;
                }
        }
        failures += bad;
        SRL::Debug::Print(1, lines++, "C  n %3d: wrong %d", n, bad);
    }
    SRL::Debug::Print(1, lines++, "C  batches %d timeouts %d", batches, timeouts);
    SRL::Debug::Print(1, lines++, "C  start retries %d", avrStartRetries());
    SRL::Debug::Print(1, lines + 1, failures == 0 && timeouts == 0 ? "RESULT OK" : "RESULT CHECK ABOVE");

    while (true) SRL::Core::Synchronize();
    return 0;
}
