// The game's frame mode (F_f98ad0, cdecl SetFrameMode(mode)): mode 1 runs the limiter at 30 fps, others at 60. Title,
// menus and story scenes ask for 30. MGRPC_FRAME_MODE_60=1 (experiment) keeps 60 everywhere.
#include "rt32.h"
#include <stdlib.h>

static const uint32_t RETURN_ADDRESS_SIZE = 4;
static const uint32_t MODE_30_FPS = 1;
static const uint32_t MODE_60_FPS = 0;

void F_f98ad0__orig(CPU *c);

static int keep_60(void) {
    static int cached = -1;
    if (cached < 0)
        cached = getenv("MGRPC_FRAME_MODE_60") != NULL;
    return cached;
}

void N_mgr_frame_mode(CPU *c) {
    uint32_t mode_address = c->esp + RETURN_ADDRESS_SIZE;
    if (keep_60() && *(uint32_t *)G2H(mode_address) == MODE_30_FPS)
        *(uint32_t *)G2H(mode_address) = MODE_60_FPS;
    F_f98ad0__orig(c);
    c->esp -= RETURN_ADDRESS_SIZE;
}
