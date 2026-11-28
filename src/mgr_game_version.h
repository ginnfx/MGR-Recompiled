// Which game executable this build was recompiled from. Every guest address
// in src/ comes from the table of this version (mgr_game_addresses.h), so one
// set of sources builds both the disc and the title update 4 executables.
#pragma once

// Disc release, xex version 0.0.0.4.
#define MGR_GAME_V4 4
// Disc release patched by title update 4 (default.xexp), xex version 0.0.4.4.
#define MGR_GAME_TU4 44

#ifndef MGR_GAME_VERSION
#define MGR_GAME_VERSION MGR_GAME_V4
#endif

#if MGR_GAME_VERSION != MGR_GAME_V4 && MGR_GAME_VERSION != MGR_GAME_TU4
#error "MGR_GAME_VERSION must be MGR_GAME_V4 or MGR_GAME_TU4"
#endif

// __imp__ symbol (the recompiled original) of a function alias such as
// Game_LodChooseLevel. The extra level expands the alias before pasting.
#define MGR_IMP_(symbol) __imp__##symbol
#define MGR_IMP(alias) MGR_IMP_(alias)
