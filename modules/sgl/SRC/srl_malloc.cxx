#include <srl_memory.hpp>
#include <srl_debug.hpp>
#include <errno.h>
#include <new>

// operator new/delete for plain and sized forms are defined inline in srl_memory.hpp,
// so this file only adds the C allocation functions and the aligned and nothrow forms.

extern "C"
{
    void* malloc(size_t size);
    void free(void* ptr);
    void* calloc(size_t count, size_t size);
    void* realloc(void* ptr, size_t size);
    void* memalign(size_t alignment, size_t size);
    void* aligned_alloc(size_t alignment, size_t size);
    int posix_memalign(void** result, size_t alignment, size_t size);

    void* _malloc_r(struct _reent* reent, size_t size);
    void _free_r(struct _reent* reent, void* ptr);
    void* _calloc_r(struct _reent* reent, size_t count, size_t size);
    void* _realloc_r(struct _reent* reent, void* ptr, size_t size);
    void* _memalign_r(struct _reent* reent, size_t alignment, size_t size);

    void* _sbrk(ptrdiff_t increment);
    void* _sbrk_r(struct _reent* reent, ptrdiff_t increment);
}

namespace
{
    /** @brief Alignment of every block returned by the allocators
     */
    constexpr size_t DefaultAlignment = 4;

    /** @brief Interrupt mask bits (I3-I0) of the SH-2 status register
     */
    constexpr uint32_t InterruptMaskBits = 0xF0;

    /** @brief SH-2 bus control register 1 (BCR1)
     * @note Bit 15 (MASTER) reads 1 on the slave CPU, so it tells which CPU is running
     */
    constexpr uintptr_t BusControlRegister1 = 0xFFFFFFE0;

    /** @brief BCR1 bit 15, set on the slave CPU
     */
    constexpr uint32_t SlaveModeBit = 0x8000;

    /** @brief Read the status register
     * @return Status register value
     */
    inline uint32_t GetStatusRegister()
    {
        uint32_t status;
        __asm__ volatile ("stc sr, %0" : "=r"(status) : : "memory");
        return status;
    }

    /** @brief Write the status register
     * @param status New status register value
     */
    inline void SetStatusRegister(uint32_t status)
    {
        // ldc to sr also rewrites the T bit, so "t" is listed as clobbered
        __asm__ volatile ("ldc %0, sr" : : "r"(status) : "memory", "t");
    }

    /** @brief Masks all maskable interrupts for its lifetime
     */
    class InterruptLock
    {
    private:

        /** @brief Status register value before locking
         */
        uint32_t status;

    public:

        /** @brief Save current mask level and mask all interrupts
         */
        InterruptLock() : status(GetStatusRegister())
        {
            SetStatusRegister(this->status | InterruptMaskBits);
        }

        /** @brief Restore saved mask level
         */
        ~InterruptLock()
        {
            // only I3-I0 are restored, so T/S/M/Q changes made while locked survive
            SetStatusRegister((GetStatusRegister() & ~InterruptMaskBits) | (this->status & InterruptMaskBits));
        }
    };

    /** @brief Show reason on screen and stop
     * @param reason Text to show
     * @param value Number to show under the text
     */
    [[noreturn]] void Halt(const char* reason, size_t value)
    {
        // mask all interrupts so no handler allocates or redraws while the message shows
        SetStatusRegister(GetStatusRegister() | InterruptMaskBits);

        char number[12];
        char* digit = number + sizeof(number) - 1;
        *digit = '\0';

        do
        {
            *--digit = '0' + (value % 10);
            value /= 10;
        }
        while (value != 0);

        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "SRL memory: halted");
        SRL::Debug::Print(1, 2, reason);
        SRL::Debug::Print(1, 3, digit);

        while (true) { }
    }

    /** @brief Halt when called on the slave CPU (DEBUG builds only)
     */
    inline void CheckCpu()
    {
        // the heap has no cross-CPU lock (the interrupt mask covers one CPU), so slave use is a bug
#if defined(DEBUG)
        if ((*reinterpret_cast<volatile uint32_t*>(BusControlRegister1) & SlaveModeBit) != 0)
        {
            Halt("heap used on slave CPU", 0);
        }
#endif
    }

    /** @brief Allocate from the high work RAM heap
     * @param size Number of bytes to allocate
     * @param alignment Alignment in bytes (power of two)
     * @return Pointer to the allocated space, nullptr on failure
     */
    void* Allocate(size_t size, size_t alignment)
    {
        CheckCpu();

        if (size == 0)
        {
            size = 1;
        }

        if ((alignment & (alignment - 1)) != 0 ||
            size >= SRL::Memory::HighWorkRam::GetSize() ||
            alignment >= SRL::Memory::HighWorkRam::GetSize())
        {
            return nullptr;
        }

        InterruptLock lock;

        // the SRL heaps only hand out 4-byte aligned blocks
        if (alignment > DefaultAlignment)
        {
            return nullptr;
        }

        return SRL::Memory::HighWorkRam::Malloc(size);
    }

    /** @brief Allocate from the high work RAM heap or halt
     * @param size Number of bytes to allocate
     * @param alignment Alignment in bytes (power of two)
     * @return Pointer to the allocated space
     */
    void* AllocateOrHalt(size_t size, size_t alignment)
    {
        // SRL builds with -fno-exceptions, so a throwing new cannot report failure
        // halting is the only safe outcome here; the nothrow variants return nullptr
        void* ptr = Allocate(size, alignment);

        if (ptr == nullptr)
        {
            Halt(alignment > DefaultAlignment ? "operator new: alignment over 4" : "operator new: out of memory",
                alignment > DefaultAlignment ? alignment : size);
        }

        return ptr;
    }

    /** @brief Free memory from any SRL heap
     * @param ptr Pointer to allocated memory
     */
    void Release(void* ptr)
    {
        if (ptr != nullptr)
        {
            CheckCpu();
            InterruptLock lock;
            SRL::Memory::Free(ptr);
        }
    }

    /** @brief Resize memory from any SRL heap
     * @param ptr Pointer to allocated memory
     * @param size New size in bytes
     * @return Pointer to the resized block, nullptr on failure or if size is 0
     */
    void* Reallocate(void* ptr, size_t size)
    {
        if (ptr == nullptr)
        {
            return Allocate(size, DefaultAlignment);
        }

        if (size == 0)
        {
            Release(ptr);
            return nullptr;
        }

        CheckCpu();

        if (size >= SRL::Memory::HighWorkRam::GetSize())
        {
            return nullptr;
        }

        InterruptLock lock;

        if (SRL::Memory::LowWorkRam::InRange(ptr))
        {
            return SRL::Memory::LowWorkRam::Realloc(ptr, size);
        }

        if (SRL::Memory::CartRam::InRange(ptr))
        {
            return SRL::Memory::CartRam::Realloc(ptr, size);
        }

        return SRL::Memory::HighWorkRam::Realloc(ptr, size);
    }
}

extern "C"
{
    void* malloc(size_t size)
    {
        return Allocate(size, DefaultAlignment);
    }

    void free(void* ptr)
    {
        Release(ptr);
    }

    void* calloc(size_t count, size_t size)
    {
        if (size != 0 && count > SIZE_MAX / size)
        {
            return nullptr;
        }

        size_t total = count * size;
        void* ptr = Allocate(total, DefaultAlignment);

        if (ptr != nullptr)
        {
            memset(ptr, 0, total);
        }

        return ptr;
    }

    void* realloc(void* ptr, size_t size)
    {
        return Reallocate(ptr, size);
    }

    void* memalign(size_t alignment, size_t size)
    {
        return Allocate(size, alignment);
    }

    void* aligned_alloc(size_t alignment, size_t size)
    {
        return Allocate(size, alignment);
    }

    int posix_memalign(void** result, size_t alignment, size_t size)
    {
        if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0)
        {
            return EINVAL;
        }

        void* ptr = Allocate(size, alignment);

        if (ptr == nullptr)
        {
            return ENOMEM;
        }

        *result = ptr;
        return 0;
    }

    void* _malloc_r(struct _reent*, size_t size)
    {
        return Allocate(size, DefaultAlignment);
    }

    void _free_r(struct _reent*, void* ptr)
    {
        Release(ptr);
    }

    void* _calloc_r(struct _reent*, size_t count, size_t size)
    {
        return calloc(count, size);
    }

    void* _realloc_r(struct _reent*, void* ptr, size_t size)
    {
        return Reallocate(ptr, size);
    }

    void* _memalign_r(struct _reent*, size_t alignment, size_t size)
    {
        return Allocate(size, alignment);
    }

    void* _sbrk(ptrdiff_t increment)
    {
        // newlib's heap would grow from _end (0x060FFC00) over SGL's system area
        // any call here means newlib's malloc was linked, so halt with the size
        Halt("newlib sbrk called, bytes:", static_cast<size_t>(increment));
    }

    void* _sbrk_r(struct _reent*, ptrdiff_t increment)
    {
        Halt("newlib sbrk called, bytes:", static_cast<size_t>(increment));
    }
}

void* operator new(size_t size, std::align_val_t alignment)
{
    return AllocateOrHalt(size, static_cast<size_t>(alignment));
}

void* operator new[](size_t size, std::align_val_t alignment)
{
    return AllocateOrHalt(size, static_cast<size_t>(alignment));
}

void* operator new(size_t size, const std::nothrow_t&) noexcept
{
    return Allocate(size, DefaultAlignment);
}

void* operator new[](size_t size, const std::nothrow_t&) noexcept
{
    return Allocate(size, DefaultAlignment);
}

void* operator new(size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return Allocate(size, static_cast<size_t>(alignment));
}

void* operator new[](size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return Allocate(size, static_cast<size_t>(alignment));
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    Release(ptr);
}

void operator delete[](void* ptr, std::align_val_t) noexcept
{
    Release(ptr);
}

void operator delete(void* ptr, size_t, std::align_val_t) noexcept
{
    Release(ptr);
}

void operator delete[](void* ptr, size_t, std::align_val_t) noexcept
{
    Release(ptr);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept
{
    Release(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept
{
    Release(ptr);
}

void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept
{
    Release(ptr);
}

void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept
{
    Release(ptr);
}

namespace std
{
    __attribute__((weak)) extern const nothrow_t nothrow;
    const nothrow_t nothrow {};
}
