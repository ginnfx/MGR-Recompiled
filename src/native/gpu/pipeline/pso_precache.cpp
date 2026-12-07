/**
 * @file    gpu/pipeline/pso_precache.cpp
 * @copyright Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *            All rights reserved.
 * @license   BSD 3-Clause License
 *            See LICENSE file in the project root for full license text.
 */
#include "gpu/pipeline/pso_precache.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>

#include "core/logging.h"
#include "core/threading.h"
#include "gpu/device.h"
#include "gpu/pipeline/pipeline_cache.h"
#include "gpu/settings.h"

namespace mgrn::gpu {

namespace {

struct WorkItem {
  PipelineState state; // value copy, carries live GuestShader*/decl*
  TokenPtr token;      // null for ungated work
};

std::mutex g_queueMutex;
std::condition_variable g_queueCv;
// Two lanes share one mutex/cv. Priority holds a load's own predicted PSOs so
// they compile ahead of the background backlog (boot replay residual + global
// coverage), the set a draw in the first frames after a load needs warm.
std::deque<WorkItem> g_priorityQueue;
std::deque<WorkItem> g_queue;
// Shaders and declarations of the items workers are building right now,
// guarded by g_queueMutex. The release path frees a destroyed shader or
// declaration only once no queued or running item points at it.
std::unordered_multiset<const void*> g_building;

void NoteBuildingLocked(const PipelineState& state, bool starting) {
  for (const void* object :
       {static_cast<const void*>(state.vertexShader), static_cast<const void*>(state.pixelShader),
        static_cast<const void*>(state.vertexDeclaration)}) {
    if (!object) continue;
    if (starting) {
      g_building.insert(object);
    } else if (auto it = g_building.find(object); it != g_building.end()) {
      g_building.erase(it);
    }
  }
}

bool UsesObject(const PipelineState& state, const void* object) {
  return state.vertexShader == object || state.pixelShader == object ||
         state.vertexDeclaration == object;
}

std::mutex g_dedupMutex;
std::unordered_set<u64> g_queuedOrDone;

std::atomic<size_t> g_buildFailures{0};

// Progress of the current burst of work (a boot or a load): reset when the
// queues drain, reported once per burst.
std::atomic<u32> g_burstQueued{0};
std::atomic<u32> g_burstDone{0};
std::atomic<i64> g_burstStartMs{0};
std::atomic<u32> g_totalDone{0};

i64 NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// Called after every item. The worker that finishes the last queued item of a
// burst reports it, so a first launch shows how long the precompile took.
void NoteItemDone() {
  g_totalDone.fetch_add(1, std::memory_order_relaxed);
  const u32 done = g_burstDone.fetch_add(1, std::memory_order_acq_rel) + 1;
  if (done != g_burstQueued.load(std::memory_order_acquire)) return;
  {
    std::lock_guard<std::mutex> lock(g_queueMutex);
    // Enqueues count under this lock, so equal counts here mean nothing is
    // queued or still compiling.
    if (g_burstQueued.load(std::memory_order_acquire) != done) return;
    g_burstQueued.store(0, std::memory_order_release);
    g_burstDone.store(0, std::memory_order_release);
  }
  MGRN_INFO("pso_precache: {} pipeline(s) ready in {} ms ({} this run)", done,
            NowMs() - g_burstStartMs.load(std::memory_order_relaxed),
            g_totalDone.load(std::memory_order_relaxed));
}

std::once_flag g_startOnce;

// Thread-local so a loader thread brackets its own loads without disturbing
// other threads or the boot replay path.
thread_local TokenPtr t_currentLoadToken;

// A throw leaves no pipeline, so the key must not stay marked as queued or done.
void ForgetQueued(const PipelineState& state) {
  std::lock_guard<std::mutex> lock(g_dedupMutex);
  g_queuedOrDone.erase(HashPipelineState(state));
}

void ProcessItem(WorkItem &item) {
  try {
    if (!GetOrCreatePipeline(item.state)) {
      // A transient failure is not cached; forget the key so the next draw that
      // needs it queues it again instead of being skipped for good.
      std::lock_guard<std::mutex> lock(g_dedupMutex);
      g_queuedOrDone.erase(HashPipelineState(item.state));
      const size_t n =
          g_buildFailures.fetch_add(1, std::memory_order_relaxed) + 1;
      if (n == 1 || (n & 0x3FF) == 0)
        MGRN_WARN("pso_precache: GetOrCreatePipeline returned null ({} total, "
                "possible device-loss/transient-alloc failure)",
                n);
    }
  } catch (const std::exception &e) {
    MGRN_ERROR("pso_precache GetOrCreatePipeline exception: {}", e.what());
    ForgetQueued(item.state);
  } catch (...) {
    MGRN_ERROR("pso_precache GetOrCreatePipeline unknown exception");
    ForgetQueued(item.state);
  }

  // Release even on a nullptr build or thrown compile so the gate cannot hang.
  if (item.token)
    item.token->ReleasePending();
}

void WorkerLoop() {
  // A load hands every worker an 8ms link at once, and at normal priority that
  // convoy preempts the render thread and the frame stretches to 300ms.
  DemoteThreadToBackground();
  for (;;) {
    WorkItem item;
    {
      std::unique_lock<std::mutex> lock(g_queueMutex);
      g_queueCv.wait(
          lock, [] { return !g_priorityQueue.empty() || !g_queue.empty(); });
      if (!g_priorityQueue.empty()) {
        item = std::move(g_priorityQueue.front());
        g_priorityQueue.pop_front();
      } else if (!g_queue.empty()) {
        item = std::move(g_queue.front());
        g_queue.pop_front();
      } else {
        continue;
      }
      NoteBuildingLocked(item.state, true);
    }
    try {
      ProcessItem(item);
    } catch (const std::exception &e) {
      MGRN_ERROR("pso_precache worker exception: {}", e.what());
    } catch (...) {
      MGRN_ERROR("pso_precache worker unknown exception");
    }
    {
      std::lock_guard<std::mutex> lock(g_queueMutex);
      NoteBuildingLocked(item.state, false);
    }
    NoteItemDone();
  }
}

void StartWorkerPool() {
  std::call_once(g_startOnce, [] {
    const unsigned hw = std::thread::hardware_concurrency();
    unsigned count = hw > 3 ? (hw * 2u) / 3u : 2u;
    if (hw > 5u && count > hw - 3u)
      count = hw - 3u; // leave 3 for the game
    if (count < 2u)
      count = 2u;
    // Never joinable: a static vector of these std::terminates if the message
    // loop unwinds to main instead of exiting via TerminateProcessNow.
    for (unsigned i = 0; i < count; ++i)
      std::thread(WorkerLoop).detach();
    MGRN_DEBUG("pso_precache: started {} compiler thread(s)", count);
  });
}

} // namespace

bool PrecacheEnabled() { return Settings::Get().PSOPrecache(); }

bool PrecacheReferences(const void* object) {
  if (!object) return false;
  std::lock_guard<std::mutex> lock(g_queueMutex);
  if (g_building.count(object)) return true;
  for (const auto* queue : {&g_priorityQueue, &g_queue}) {
    for (const WorkItem& item : *queue) {
      if (UsesObject(item.state, object)) return true;
    }
  }
  return false;
}

namespace {

// Callers gate on master switch/device readiness so a disabled precache never
// starts the pool or poisons the dedup set.
void EnqueueResolved(const PipelineState &state, TokenPtr token,
                     bool priority) {
  const u64 key = HashPipelineState(state);
  {
    std::lock_guard<std::mutex> lock(g_dedupMutex);
    if (!g_queuedOrDone.insert(key).second)
      return;
  }

  StartWorkerPool();

  if (token)
    token->AddPending();
  {
    std::lock_guard<std::mutex> lock(g_queueMutex);
    if (g_burstQueued.fetch_add(1, std::memory_order_acq_rel) == 0)
      g_burstStartMs.store(NowMs(), std::memory_order_relaxed);
    if (priority)
      g_priorityQueue.push_back(WorkItem{state, std::move(token)});
    else
      g_queue.push_back(WorkItem{state, std::move(token)});
  }
  g_queueCv.notify_one();
}

} // namespace

void EnqueuePipeline(const PipelineState &state) {
  if (!PrecacheEnabled() || !Video::HostDevice())
    return;
  TokenPtr token = t_currentLoadToken; // auto-attach to active load capture
  // Capture before the move: argument evaluation order is unspecified, and
  // std::move(token) below would otherwise race static_cast<bool>(token).
  const bool priority = static_cast<bool>(token);
  EnqueueResolved(state, std::move(token), priority);
}

void EnqueuePipelinePriority(const PipelineState &state) {
  if (!PrecacheEnabled() || !Video::HostDevice())
    return;
  EnqueueResolved(state, nullptr, true); // ignore t_currentLoadToken
}

void BeginLoadCapture() {
  t_currentLoadToken = std::make_shared<CompileToken>();
}

void EndLoadCapture() {
  TokenPtr token = std::move(t_currentLoadToken);
  t_currentLoadToken.reset();
  if (!token)
    return;
  const u32 enqueued = token->Total();
  if (enqueued == 0)
    return; // load reused only warm pipelines, nothing to do

  // Pushed to the priority lane and warm ahead of background work, so a heavy
  // load spawn still can't freeze the load thread for hundreds of ms.
  MGRN_DEBUG("pso_precache: load queued {} priority pipeline(s) (cache total {})",
           enqueued, PipelineCacheSize());
}

} // namespace mgrn::gpu
