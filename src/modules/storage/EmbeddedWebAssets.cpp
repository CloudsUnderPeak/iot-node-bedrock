#include "EmbeddedWebAssets.h"

#include <cstring>

#include "EmbeddedWebAssets.generated.h"

Result EmbeddedWebAssets::begin() {
  ready_ = EmbeddedWebGenerated::kAssetCount > 0 &&
           find("/index.html") != nullptr;
  return ready_ ? okResult()
                : storageError("embedded frontend index is missing");
}

bool EmbeddedWebAssets::ready() const {
  return ready_;
}

const EmbeddedWebAsset *EmbeddedWebAssets::find(const char *path) const {
  if (path == nullptr) return nullptr;
  const char *normalized = strcmp(path, "/") == 0 ? "/index.html" : path;
  for (size_t i = 0; i < EmbeddedWebGenerated::kAssetCount; ++i) {
    if (strcmp(normalized, EmbeddedWebGenerated::kAssets[i].path) == 0) {
      return &EmbeddedWebGenerated::kAssets[i];
    }
  }
  return nullptr;
}

size_t EmbeddedWebAssets::count() const {
  return EmbeddedWebGenerated::kAssetCount;
}

size_t EmbeddedWebAssets::payloadBytes() const {
  return EmbeddedWebGenerated::kPayloadBytes;
}
