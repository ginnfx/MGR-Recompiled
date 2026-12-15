// Natives for MGR's statically linked CRT routines that translated code can't run as compiled: memcpy and memmove
// branch through jump tables into the middle of their tail-copy blocks, which the translator doesn't see as targets.
// Both are cdecl (dst, src, n) -> dst; the native wrapper does the guest's ret (see native.txt).
#include "rt32.h"
#include <string.h>

void N_mgr_memmove(CPU *c) {
    uint32_t destination = ARG(0), source = ARG(1), length = ARG(2);
    if (length)
        memmove(G2H(destination), G2H(source), length);
    c->eax = destination;
}
