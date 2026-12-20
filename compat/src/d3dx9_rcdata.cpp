// RCDATA resources of the game's resource script (Neuz/WinMain.rc), needed by D3DXAssembleShaderFromResource:
// IDR_DATA1 (151) is the skinning vertex shader used by CreateSkinningVS.
// The script is embedded at build time from the game tree and parsed on first use, so this layer carries no
// copy of game data. It is found through the include path (<game>/Program/Neuz).
#include "ff_prefix.h"

__asm__(".section __DATA,__const\n.globl _ff_winmain_rc\n_ff_winmain_rc:\n.incbin \"WinMain.rc\"\n"
        ".globl _ff_winmain_rc_end\n_ff_winmain_rc_end:\n.text\n");
extern "C" const char ff_winmain_rc[], ff_winmain_rc_end[];

// "<name> RCDATA BEGIN 0x7376, 0x312e, ... END": 16-bit little-endian words, as the resource compiler reads them.
static bool ff_parse_rcdata(const char* name, std::vector<unsigned char>& out) {
    std::string rc(ff_winmain_rc, (size_t)(ff_winmain_rc_end - ff_winmain_rc));
    std::string head = std::string(name) + " RCDATA";
    size_t p = rc.find(head);
    if (p == std::string::npos) return false;
    p = rc.find("BEGIN", p);
    size_t end = rc.find("\nEND", p);
    if (p == std::string::npos || end == std::string::npos) return false;
    for (p += 5; p < end;) {
        size_t x = rc.find("0x", p);
        if (x == std::string::npos || x >= end) break;
        unsigned w = (unsigned)strtoul(rc.c_str() + x, NULL, 16);
        out.push_back((unsigned char)(w & 0xff));
        out.push_back((unsigned char)(w >> 8));
        p = x + 2;
    }
    return !out.empty();
}

bool ff_d3dx_rcdata(unsigned id, const unsigned char** data, unsigned* size) {
    static std::vector<unsigned char> idr_data1;
    static bool tried = false, ok = false;
    if (id != 151) return false;                       // IDR_DATA1; IDR_DATA2/3 are effect sources (unused)
    if (!tried) { tried = true; ok = ff_parse_rcdata("IDR_DATA1", idr_data1); }
    if (!ok) return false;
    *data = idr_data1.data();
    *size = (unsigned)idr_data1.size();
    return true;
}
