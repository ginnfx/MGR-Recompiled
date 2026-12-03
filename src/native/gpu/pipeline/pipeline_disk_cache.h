/**
 * @file    gpu/pipeline/pipeline_disk_cache.h
 * @brief   The driver pipeline cache kept on disk (<cache_root>/pipelines.bin)
 *          so pipelines built in an earlier run load instead of compiling.
 */
#pragma once

#include <filesystem>

namespace plume {
struct RenderDevice;
}

namespace mgrn::gpu {

// Loads <cacheRoot>/pipelines.bin into the device's pipeline cache and starts
// the periodic save. Call once, while no other thread creates pipelines. A
// file from another build, driver or GPU is dropped and rebuilt.
void LoadPipelineDiskCache(plume::RenderDevice *device,
                           const std::filesystem::path &cacheRoot);

// True when this run started from a saved cache (false on a first launch or
// after a stale file was dropped).
bool PipelineDiskCacheLoaded();

// Called for every pipeline the renderer builds, so the next save knows there
// is something new to write.
void NotePipelineDiskCacheBuild();

// Writes the cache now if pipelines were built since the last save. Safe from
// any thread.
void SavePipelineDiskCache();

} // namespace mgrn::gpu
