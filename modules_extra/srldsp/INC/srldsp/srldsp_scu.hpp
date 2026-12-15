#pragma once

// EXPERIMENTAL SCU DSP loader for programs that srldspc builds from .udsp or .asm sources. Not run on hardware yet.
// Include after <srl.hpp>. The generated header (NAME.udsp.h) gives a SrlDspImage; Run() loads and starts it.
#include <srl.hpp>
#include <srl_scu.hpp>
#include <srldsp/srldsp.h>

namespace SrlDsp
{
    namespace Scu
    {
        /** @brief Replaces one program word after the image is copied into program RAM */
        struct Patch
        {
            uint16_t word;
            uint32_t value;
        };

        namespace Detail
        {
            constexpr uintptr_t HighWorkRamStart = 0x06000000UL;
            constexpr uintptr_t HighWorkRamEnd = 0x06100000UL;
            constexpr uint32_t ExecutingBit = 0x00010000UL;
            constexpr uint32_t DmaActiveBit = 0x00800000UL;
            constexpr uint16_t MaxWords = 256;
        }

        /** @brief True if a DSP program can reach this buffer by DMA: 8-byte aligned, in high work RAM
         * @details A cache-through (0x2xxxxxxx) address is accepted; the cache alias bits are dropped.
         */
        inline bool Usable(const void* pointer)
        {
            const uintptr_t address = reinterpret_cast<uintptr_t>(pointer) & 0x1FFFFFFFUL;
            return (address & 7U) == 0U && address >= Detail::HighWorkRamStart && address < Detail::HighWorkRamEnd;
        }

        /** @brief Makes a patch for a word that is "MVI imm25,destination" with an address placeholder
         * @details The immediate is the byte address divided by 8, the convention winder and the scale sample use
         * (the program shifts it left once to get the DSP's word address). The destination field of the original
         * word is kept.
         * @return false, and the patch is not filled, if the word is not an unconditional MVI or the buffer is not Usable()
         */
        inline bool AddressPatch(const SrlDspImage& image, uint16_t word, const void* buffer, Patch& patch)
        {
            if (image.target != SRLDSP_TARGET_SCU || (uint32_t)word * 4U >= (uint32_t)image.size || !Usable(buffer))
            {
                return false;
            }

            const uint32_t original = reinterpret_cast<const uint32_t*>(image.data)[word];

            // Bits 31-30 = 10 is MVI, bit 25 clear is the unconditional form.
            if ((original >> 30) != 2U || ((original >> 25) & 1U) != 0U)
            {
                return false;
            }

            const uintptr_t address = reinterpret_cast<uintptr_t>(buffer) & 0x1FFFFFFFUL;
            patch.word = word;
            patch.value = (original & ~0x01FFFFFFUL) | (uint32_t)((address >> 3) & 0x01FFFFFFUL);
            return true;
        }

        /** @brief Copy a program into program RAM at address 0 and apply the patches
         * @return false, and nothing is loaded, if the image is not an SCU program, does not fit, or a patch is out of range
         */
        inline bool Load(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0)
        {
            if (image.target != SRLDSP_TARGET_SCU || image.size == 0U || (image.size & 3U) != 0U ||
                image.size > Detail::MaxWords * 4U)
            {
                return false;
            }

            const uint16_t words = (uint16_t)(image.size / 4U);

            for (uint16_t index = 0; index < patchCount; index++)
            {
                if (patches[index].word >= words)
                {
                    return false;
                }
            }

            SRL::SCU::DSP::LoadProgram(0, reinterpret_cast<const uint32_t*>(image.data), words);

            for (uint16_t index = 0; index < patchCount; index++)
            {
                SRL::SCU::DSP::LoadProgram((uint8_t)patches[index].word, &patches[index].value, 1);
            }

            return true;
        }

        /** @brief Start the loaded program at program address `entry` */
        inline void Start(uint8_t entry = 0)
        {
            SRL::SCU::DSP::Start(entry);
        }

        /** @brief True while the DSP executes or a DSP DMA runs. Programs that finish with END (not ENDI) need this
         * instead of SRL::SCU::DSP::CheckEnd(), which waits for the end interrupt.
         */
        inline bool IsRunning()
        {
            const uint32_t control = SRL::SCU::DSP::ReadRegister32(SRL::SCU::DSP::RegisterMap::RwCtrl);
            return (control & (Detail::ExecutingBit | Detail::DmaActiveBit)) != 0U;
        }

        /** @brief Load, start, and optionally wait for the program to finish
         * @return false if Load() refused the image
         */
        inline bool Run(const SrlDspImage& image, const Patch* patches = nullptr, uint16_t patchCount = 0, bool wait = true)
        {
            if (!Load(image, patches, patchCount))
            {
                return false;
            }

            Start(0);

            while (wait && IsRunning())
            {
            }

            return true;
        }
    }
}

/** @brief The plan's name for SrlDsp::Scu::Run */
inline bool srlDspScuRun(const SrlDspImage& image, const SrlDsp::Scu::Patch* patches = nullptr, uint16_t patchCount = 0, bool wait = true)
{
    return SrlDsp::Scu::Run(image, patches, patchCount, wait);
}
