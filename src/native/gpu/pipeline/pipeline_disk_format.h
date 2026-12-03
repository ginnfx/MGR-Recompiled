/**
 * @file    gpu/pipeline/pipeline_disk_format.h
 * @brief   File layout of <cache_root>/pipelines.bin: a small header and the
 *          driver's pipeline cache blob.
 */
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace mgrn::gpu {

// The blob that follows starts with the Vulkan pipeline cache header, which
// plume checks against the device before handing it to the driver.
struct PipelineDiskCacheHeader {
  char magic[8];
  uint32_t formatVersion;
  uint32_t headerSize;
  uint64_t dataSize;
  uint64_t dataHash;  // XXH3-64 of the blob
};

inline constexpr uint32_t kPipelineDiskCacheVersion = 1;

// The blob inside 'file', or empty when the file is truncated, from another
// format version, or fails its hash.
std::span<const uint8_t> UnwrapPipelineDiskCache(std::span<const uint8_t> file);

std::vector<uint8_t> WrapPipelineDiskCache(std::span<const uint8_t> blob);

}  // namespace mgrn::gpu
