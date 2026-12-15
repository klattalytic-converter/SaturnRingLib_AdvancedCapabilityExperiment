#include <srl.hpp>
#include <yaul_srl/dbgio.h>

namespace
{
    uint8_t homeX = 0;
    uint8_t cursorX = 0;
    uint8_t cursorY = 0;

    uint8_t Columns()
    {
        const int16_t columns = SRL::TV::Width / 8;
        return (columns > 0 && columns < 64) ? static_cast<uint8_t>(columns) : 64;
    }

    char Printable(char c)
    {
        if (c == '\x10')
        {
            return '>';
        }

        return (c < 0x20 || c > 0x7E) ? '?' : c;
    }
}

extern "C" void yaul_srl_dbgio_home(uint8_t x, uint8_t y)
{
    homeX = x;
    cursorX = x;
    cursorY = y;
}

extern "C" void dbgio_puts(const char *text)
{
    const uint8_t columns = Columns();
    // Flushes hold at most Columns() (<= 64) characters, so 64 plus the NUL fit.
    char line[64 + 1];
    uint8_t used = 0;

    for (const char *c = text; ; c++)
    {
        const bool flush = (*c == '\0') || (*c == '\n') || (cursorX + used >= columns);

        if (flush && used != 0)
        {
            line[used] = '\0';
            // The 3-argument Print is the non-format overload, so a % in the text is printed as is.
            SRL::Debug::Print(cursorX, cursorY, line);
            cursorX += used;
            used = 0;
        }

        if (*c == '\0')
        {
            break;
        }

        if (*c == '\n')
        {
            cursorX = homeX;
            cursorY++;
        }
        else if (cursorX < columns)
        {
            line[used++] = Printable(*c);
        }
    }
}
