/**
 * @file    core/threading.cpp
 * @copyright Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *            All rights reserved.
 * @license   BSD 3-Clause - see LICENSE
 */
#include "core/threading.h"

#include <chrono>
#include <cstdlib>
#include <thread>

#include "core/logging.h"

#include <rex/ppc.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

#if defined(_WIN32)
#include "core/windows_lean.h"
#else
#include <sys/resource.h>
#if defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#endif
#endif

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#if defined(_WIN32)
namespace {
#if defined(__x86_64__) || defined(_M_X64)
inline void CpuPause() { _mm_pause(); }
#else
inline void CpuPause() { std::this_thread::yield(); }
#endif
}  // namespace
#endif

namespace mgrn {

void DemoteThreadToBackground() {
#if defined(_WIN32)
  ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__APPLE__)
  // Only this thread: PRIO_PROCESS with who=0 would renice the whole game.
  ::pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#else
  ::setpriority(PRIO_PROCESS, 0, 10);
#endif
}

void TerminateProcessNow(int exit_code) {
#if defined(_WIN32)
  ::TerminateProcess(::GetCurrentProcess(),
                     static_cast<unsigned int>(exit_code));
  // TerminateProcess can return before the caller halts, so spin and nothing
  // runs past here.
  for (;;) {
    CpuPause();
  }
#else
  std::_Exit(exit_code);
#endif
}

}  // namespace mgrn

// PPC kernel bypass for NtSuspendThread.
u32 NtSuspendThread_hook(u32 handle) {
  auto thread =
      REX_KERNEL_OBJECTS()->LookupObject<rex::system::XThread>(handle);
  if (thread)
    thread->Suspend();
  return 0;
}
REX_HOOK(rex_NtSuspendThread, NtSuspendThread_hook);

// PPC kernel bypass for ResumeThread.
u32 ResumeThread_hook(u32 handle) {
  auto thread =
      REX_KERNEL_OBJECTS()->LookupObject<rex::system::XThread>(handle);
  // ResumeThread returns the previous suspend count, or -1 on failure.
  if (!thread) return 0xFFFFFFFFu;
  uint32_t previous = 0;
  if (thread->Resume(&previous) != 0) return 0xFFFFFFFFu;
  return previous;
}
REX_HOOK(rex_ResumeThread, ResumeThread_hook);
