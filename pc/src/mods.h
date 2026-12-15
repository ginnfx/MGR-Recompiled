// The mods folder (<data dir>/mods, see mod_overlay.h) hooked into the runtime's path lookup
#pragma once

// Loads <data dir>/mods (created if missing) unless MGRPC_NO_MODS is set. Call before the game starts.
void mods_setup(void);
