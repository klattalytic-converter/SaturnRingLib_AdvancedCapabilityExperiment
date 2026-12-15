#pragma once

// Loads packed .snd sound banks into CalyPonè. Needs the decompression module:
//   MODULES_EXTRA = decompression calypone
// The .snd format and the PcmCompress.py packer come from Ponesound-SRL (MIT, maschine).

#include <srl.hpp>
#include <decompression.hpp>
#include <calypone/pcmsys.h>

namespace SRL::Calypone
{
    /** @brief Header in front of every sound in a .snd file. All fields are big-endian. */
    struct SndHeader
    {
        /** @brief 1 = 8-bit PCM, 0 = 16-bit PCM */
        uint16_t bitDepth;

        /** @brief Sample rate in Hz, for example 15360 */
        uint16_t sampleRate;

        /** @brief Size of the LZSS data, 0 when the sound is stored raw */
        uint32_t compressedSize;

        /** @brief Size of the PCM data */
        uint32_t originalSize;
    };

    /** @brief Load the sounds of a packed .snd file into sound RAM
     * @details Call after load_drv(). The file name is a disc-root name in capitals and 8.3 form, for example
     * "CAT.SND". Sounds that do not fit, or that exceed the PCM limits of load_8bit_pcm and load_16bit_pcm
     * (64 KB for 8-bit, 128 KB for 16-bit), stop the loading.
     * @param fileName Disc file name
     * @param sounds Receives the sound number of each loaded sound
     * @param maxSounds Size of the sounds array
     * @return Number of sounds loaded, or -1 when the file cannot be opened
     */
    inline int LoadSnd(const char* fileName, int16_t* sounds, int maxSounds)
    {
        SRL::Cd::File file(fileName);

        if (!file.Open())
        {
            return -1;
        }

        int count = 0;

        while (count < maxSounds)
        {
            SndHeader header;

            if (file.Read(sizeof(SndHeader), &header) != static_cast<int32_t>(sizeof(SndHeader)))
            {
                break;
            }

            // The sound RAM copy works in 32-bit words, so the buffer is rounded up to a multiple of 4
            const uint32_t paddedSize = (header.originalSize + 3) & ~3u;
            uint8_t* pcm = new uint8_t[paddedSize];
            pcm[paddedSize - 1] = 0;
            bool ok = false;

            if (header.compressedSize == 0)
            {
                ok = file.Read(header.originalSize, pcm) == static_cast<int32_t>(header.originalSize);
            }
            else
            {
                uint8_t* packed = new uint8_t[header.compressedSize];

                if (file.Read(header.compressedSize, packed) == static_cast<int32_t>(header.compressedSize))
                {
                    SRL::Decompression::Lzss::Decompress(packed, pcm, header.originalSize);
                    ok = true;
                }

                delete[] packed;
            }

            const short number = ok ? load_pcm_memory(pcm, static_cast<int>(header.originalSize), header.sampleRate,
                                                      header.bitDepth == 1) : -1;
            delete[] pcm;

            if (number < 0)
            {
                break;
            }

            sounds[count++] = number;
        }

        return count;
    }
}
