#pragma once

#include "libavr/avr.h"

namespace AVR
{
    inline bool Init()
    {
        return avrInit() == 0;
    }

    // Owns one AvrBuffer. libavr keeps a pointer to it, so it cannot be copied or moved.
    class Buffer
    {
    public:
        Buffer() = default;

        explicit Buffer(const AvrBufferDesc &desc)
        {
            Create(desc);
        }

        ~Buffer()
        {
            Destroy();
        }

        Buffer(const Buffer &) = delete;
        Buffer &operator=(const Buffer &) = delete;

        bool Create(const AvrBufferDesc &desc)
        {
            Destroy();
            valid = avrCreateBuffer(&buffer, &desc) == 0;
            return valid;
        }

        void Destroy()
        {
            if (valid)
            {
                avrDestroyBuffer(&buffer);
                valid = false;
            }
        }

        bool IsValid() const
        {
            return valid;
        }

        void Upload(int stream, const vertex_aos_t *vertices, int count)
        {
            avrUploadStream(&buffer, stream, vertices, count);
        }

        bool Begin(const int16_t *matrix)
        {
            return avrBeginUniform(&buffer, matrix) == 0;
        }

        bool Begin(const int16_t *const matrices[AVR_MAX_STREAMS])
        {
            return avrBegin(&buffer, matrices) == 0;
        }

        bool Wait()
        {
            return avrWait(&buffer) == 0;
        }

        AvrBuffer *Get()
        {
            return &buffer;
        }

    private:
        AvrBuffer buffer = {};
        bool valid = false;
    };
}
