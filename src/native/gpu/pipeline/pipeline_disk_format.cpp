/**
 * @file    gpu/pipeline/pipeline_disk_format.cpp
 */
#include "gpu/pipeline/pipeline_disk_format.h"

#include <cstring>

#include <xxhash.h>

namespace mgrn::gpu {

namespace {

constexpr char kMagic[8] = {'M', 'G', 'R', 'P', 'I', 'P', 'E', '1'};

} // namespace

std::span<const uint8_t> UnwrapPipelineDiskCache(std::span<const uint8_t> file) {
  PipelineDiskCacheHeader header{};
  if (file.size() < sizeof(header))
    return {};
  std::memcpy(&header, file.data(), sizeof(header));
  if (std::memcmp(header.magic, kMagic, sizeof(kMagic)) != 0 ||
      header.formatVersion != kPipelineDiskCacheVersion ||
      header.headerSize != sizeof(header) ||
      header.dataSize != file.size() - sizeof(header))
    return {};
  const auto blob = file.subspan(sizeof(header));
  if (XXH3_64bits(blob.data(), blob.size()) != header.dataHash)
    return {};
  return blob;
}

std::vector<uint8_t> WrapPipelineDiskCache(std::span<const uint8_t> blob) {
  PipelineDiskCacheHeader header{};
  std::memcpy(header.magic, kMagic, sizeof(kMagic));
  header.formatVersion = kPipelineDiskCacheVersion;
  header.headerSize = sizeof(header);
  header.dataSize = blob.size();
  header.dataHash = XXH3_64bits(blob.data(), blob.size());
  std::vector<uint8_t> file(sizeof(header) + blob.size());
  std::memcpy(file.data(), &header, sizeof(header));
  if (!blob.empty())
    std::memcpy(file.data() + sizeof(header), blob.data(), blob.size());
  return file;
}

} // namespace mgrn::gpu
