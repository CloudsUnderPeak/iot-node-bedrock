#pragma once

#include "core/Result.h"
#include "modules/config/model/DeviceConfig.h"

class ConfigService {
 public:
  DeviceConfig value = defaultDeviceConfig();
  Result commitResult = okResult();
  unsigned commitCount = 0;

  DeviceConfig snapshot() const { return value; }
  Result commit(const DeviceConfig &updated) {
    ++commitCount;
    if (commitResult.ok()) value = updated;
    return commitResult;
  }
};
