#include <srl.hpp>
#include <truemotion/tm_player.h>

extern "C" int32_t tm_srl_change_dir(const char* name)
{
    return SRL::Cd::ChangeDir(name);
}

extern "C" void tm_srl_attach_vblank(void)
{
    static bool attached = false;

    if (!attached)
    {
        // Event::operator+= may reallocate the callback vector that the vblank interrupt walks,
        // so the callback is added once and never removed
        SRL::Core::OnVblank += tm_vblank;
        attached = true;
    }
}
