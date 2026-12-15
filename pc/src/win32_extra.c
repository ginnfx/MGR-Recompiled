// Windows imports MGR uses that the framework's runtime doesn't have yet. The runtime gives every unimplemented import
// a weak stub, so these strong definitions replace them. Candidates to send upstream to the framework.
#include "rt32.h"
#include <string.h>

#define S_OK 0
#define E_NOTIMPL 0x80004001u

// ---- user32 ----
SHIM(user32_UnregisterClassA, 2) {
    return 1;
}
// wvsprintfA(buffer, format, va_list): only the debug log uses it; an empty string keeps the buffer valid
SHIM(user32_wvsprintfA, 3) {
    if (ARG(0))
        wr8(ARG(0), 0);
    return 0;
}

// ---- kernel32 ----
SHIM(kernel32_GetThreadPriority, 1) {
    return 0;   // THREAD_PRIORITY_NORMAL
}
SHIM(kernel32_HeapQueryInformation, 5) {
    return 0;   // not supported: the caller keeps its defaults
}
SHIM(kernel32_HeapSetInformation, 4) {
    return 1;
}
SHIM(kernel32_GlobalSize, 1) {
    return ARG(0) ? gmsize(ARG(0)) : 0;
}
SHIM(kernel32_CancelIo, 1) {
    return 1;   // file reads complete before they return
}
SHIM(kernel32_OpenThread, 3) {
    return 0;   // no handle to another thread (affinity tweaks skip it)
}

// ---- ole32 ----
SHIM(ole32_OleInitialize, 1) {
    return S_OK;
}
SHIM(ole32_OleUninitialize, 0) {
    return 0;
}
SHIM(ole32_CreateStreamOnHGlobal, 3) {
    if (ARG(2))
        wr32(ARG(2), 0);
    return E_NOTIMPL;
}
