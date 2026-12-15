#pragma once

// EXPERIMENTAL, see README.md. Include after <srl.hpp>; srl.hpp does not include srl_scu.hpp.
#include <srl.hpp>
#include <srl_scu.hpp>

#include "winder_dsp.h"

namespace Winder
{
    enum class Program : uint8_t
    {
        /** @brief winder.asm: tests every vertex against a table of portals */
        Winder,

        /** @brief winder2.asm: tests every vertex against one portal */
        Winder2
    };

    /** @brief The four memory areas the DSP program reads and writes by DMA
     * @details All four must lie in high work RAM and be 8-byte aligned. A cache-through (0x2xxxxxxx) address
     * is accepted. Layouts are in README.md.
     */
    struct Buffers
    {
        /** @brief 8 words read by the DSP */
        const void* input;

        /** @brief 16-byte vertex records, the DSP writes the clip flag (4th word) of each */
        void* vertices;

        /** @brief 56-byte portal records */
        const void* portals;

        /** @brief 2 words written by the DSP when it finishes: 1, then the number of vertices clipped in */
        void* report;
    };

    namespace Detail
    {
        constexpr uintptr_t HighWorkRamStart = 0x06000000UL;
        constexpr uintptr_t HighWorkRamEnd = 0x06100000UL;

        // Words 1 to 4 of both programs are "MVI imm25,MC1" with a placeholder: byte address >> 3.
        constexpr uint32_t MviMc1 = 0x84000000UL;
        constexpr uint32_t ImmediateMask = 0x01FFFFFFUL;

        constexpr uint32_t ProgramExecutingBit = 0x00010000UL;
        constexpr uint32_t DmaActiveBit = 0x00800000UL;

        inline uintptr_t PhysicalAddress(const void* pointer)
        {
            // Drops bits 29-31, the cache-through (0x2xxxxxxx) and purge (0x4xxxxxxx) alias bits.
            return reinterpret_cast<uintptr_t>(pointer) & 0x1FFFFFFFUL;
        }

        inline bool Usable(const void* pointer)
        {
            const uintptr_t address = PhysicalAddress(pointer);
            return (address & 7U) == 0U && address >= HighWorkRamStart && address < HighWorkRamEnd;
        }

        inline uint32_t Header(const void* pointer)
        {
            // MVI takes the address in 8-byte units, which is why Usable() requires 8-byte alignment.
            return MviMc1 | ((PhysicalAddress(pointer) >> 3) & ImmediateMask);
        }
    }

    /** @brief Write a program into SCU DSP program RAM at address 0, with the four buffer addresses patched in
     * @return false, and nothing is loaded, if an address is not 8-byte aligned or not in high work RAM
     */
    inline bool Load(Program program, const Buffers& buffers)
    {
        if (!Detail::Usable(buffers.input) || !Detail::Usable(buffers.vertices) ||
            !Detail::Usable(buffers.portals) || !Detail::Usable(buffers.report))
        {
            return false;
        }

        const bool first = (program == Program::Winder);
        const uint32_t* words = first ? winder_program : winder2_program;
        const uint16_t count = first ? WINDER_PROGRAM_WORDS : WINDER2_PROGRAM_WORDS;
        const uint32_t header[4] =
        {
            Detail::Header(buffers.input),
            Detail::Header(buffers.vertices),
            Detail::Header(buffers.portals),
            Detail::Header(buffers.report)
        };

        SRL::SCU::DSP::LoadProgram(0, words, 1);
        SRL::SCU::DSP::LoadProgram(1, header, 4);
        SRL::SCU::DSP::LoadProgram(5, words + 5, count - 5);
        return true;
    }

    /** @brief Start the loaded program at address 0 */
    inline void Start()
    {
        SRL::SCU::DSP::Start(0);
    }

    /** @brief True while the DSP executes. Use this, not SRL::SCU::DSP::CheckEnd(): both programs end with END */
    inline bool IsRunning()
    {
        const uint32_t control = SRL::SCU::DSP::ReadRegister32(SRL::SCU::DSP::RegisterMap::RwCtrl);
        // EX (bit 16, program running) or T0 (bit 23, DMA active): either one means the DSP is busy.
        return (control & (Detail::ProgramExecutingBit | Detail::DmaActiveBit)) != 0U;
    }
}
