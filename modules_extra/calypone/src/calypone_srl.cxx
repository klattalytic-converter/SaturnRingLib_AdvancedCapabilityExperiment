#include <srl.hpp>
#include "calypone_srl.h"

extern "C" void * calypone_srl_alloc(unsigned int size)
{
    return SRL::Memory::HighWorkRam::Malloc(size);
}

extern "C" void calypone_srl_free(void * ptr)
{
    SRL::Memory::HighWorkRam::Free(ptr);
}

// Call once, from the main thread: the handler vector may reallocate while the vblank interrupt walks it.
extern "C" void calypone_srl_add_vblank(void (*handler)(void))
{
    SRL::Core::OnVblank += handler;
}

extern "C" void calypone_srl_synchronize(void)
{
    SRL::Core::Synchronize();
}

extern "C" void calypone_srl_cd_init(void)
{
    SRL::Cd::Initialize();
}
