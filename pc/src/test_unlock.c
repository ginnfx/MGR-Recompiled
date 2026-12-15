// Test only: MGRPC_TEST_UNLOCK_CHAPTERS=1 reports every chapter as cleared, so scripted runs can open any chapter
// from the chapter menu without playing the story first (the 360 app does the same in src/mgr_test_unlock.cpp).
//
// F_9c5130(stage, difficulty) is the game's "chapter cleared" check (the PC counterpart of the 360's
// sub_82C35600): __thiscall on the progress object at 0x1b5d1e0, ret 8; difficulty -1 asks about any of the five.
// It reads the clear records at 0x1b6f434 + (stage * 5 + difficulty) * 0xc0 and returns 1 or 0 in eax.
#include "rt32.h"
#include <stdlib.h>
#include <string.h>

void F_9c5130__orig(CPU *c);

// The native wrapper (native.txt) pops the return address after this returns; the original's own ret already did
// it together with the two arguments, so put those 4 bytes back.
static const uint32_t RETURN_ADDRESS_SIZE = 4;

static int unlock_all_chapters(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("MGRPC_TEST_UNLOCK_CHAPTERS");
        enabled = value && !strcmp(value, "1");
    }
    return enabled;
}

void N_mgr_chapter_cleared(CPU *c) {
    F_9c5130__orig(c);
    c->esp -= RETURN_ADDRESS_SIZE;
    if (unlock_all_chapters() && (c->eax & 0xFF) == 0)
        c->eax = 1;
}

// F_9c51b0(stage, difficulty): the menus' "stage reached" check (called with stages 2..9 from the main and chapter
// menus); same convention as F_9c5130.
void F_9c51b0__orig(CPU *c);

void N_mgr_stage_reached(CPU *c) {
    F_9c51b0__orig(c);
    c->esp -= RETURN_ADDRESS_SIZE;
    if (unlock_all_chapters() && c->eax == 0)
        c->eax = 1;
}
