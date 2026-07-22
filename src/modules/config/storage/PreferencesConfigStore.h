#pragma once

#include <Preferences.h>

#include "modules/config/model/DeviceConfig.h"

// Thin adapter around Arduino Preferences. Keeping NVS access behind this class
// makes the config module replaceable if we later move to ESP-IDF NVS APIs.
class PreferencesConfigStore {
 public:
  Result load(DeviceConfig &config);
  Result save(const DeviceConfig &config);
};
