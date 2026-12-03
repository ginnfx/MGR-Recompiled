// pipelines.bin round trip, and the stale or damaged files the loader drops.
#include "gpu/pipeline/pipeline_disk_format.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace mgrn::gpu;

int main() {
  const std::vector<uint8_t> blob = {1, 2, 3, 4, 5, 6, 7, 8, 9};
  std::vector<uint8_t> file = WrapPipelineDiskCache(blob);
  assert(file.size() == sizeof(PipelineDiskCacheHeader) + blob.size());

  const auto back = UnwrapPipelineDiskCache(file);
  assert(std::vector<uint8_t>(back.begin(), back.end()) == blob);

  // Truncated (a quit during a write that skipped the rename) or grown.
  assert(UnwrapPipelineDiskCache(std::span(file).first(file.size() - 1)).empty());
  std::vector<uint8_t> longer = file;
  longer.push_back(0);
  assert(UnwrapPipelineDiskCache(longer).empty());
  assert(UnwrapPipelineDiskCache(std::span(file).first(4)).empty());
  assert(UnwrapPipelineDiskCache({}).empty());

  // A flipped data byte fails the hash.
  std::vector<uint8_t> damaged = file;
  damaged.back() ^= 0xFF;
  assert(UnwrapPipelineDiskCache(damaged).empty());

  // Another format version or magic is dropped.
  std::vector<uint8_t> other = file;
  other[offsetof(PipelineDiskCacheHeader, formatVersion)] += 1;
  assert(UnwrapPipelineDiskCache(other).empty());
  other = file;
  other[0] = 'X';
  assert(UnwrapPipelineDiskCache(other).empty());

  // An empty blob still round-trips (the loader then has nothing to load).
  const auto empty = WrapPipelineDiskCache({});
  assert(UnwrapPipelineDiskCache(empty).empty());
  return 0;
}
