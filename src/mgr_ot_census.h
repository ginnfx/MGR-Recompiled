// Ordering-table census (research): which render callbacks run, at which
// priority, and for the generic 2D callback which object class (vtable) each
// entry draws. Set mgr_ot_census to a label (the test script's `set`); the
// entries seen while that label is active are written to the log when the
// label changes. Empty (the default) turns it off. Render thread only.
#pragma once

#include <cstdint>

// True while a label is set (selects the executor's slow path).
bool MgrOtCensusActive();

// Once per executor run, before its entries: notices a label change and
// writes the previous label's entries.
void MgrOtCensusBeginExecution();

// One executed entry. vtable/draw are 0 for callbacks other than the generic
// 2D callback.
void MgrOtCensusNote(uint32_t callback, uint32_t key_word, uint32_t vtable, uint32_t draw);
