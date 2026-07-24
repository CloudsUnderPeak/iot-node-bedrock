#pragma once

#include <Preferences.h>

#include "ConfigStore.h"

// Thin adapter around Arduino Preferences. Keeping NVS access behind this class
// makes the config module replaceable if we later move to ESP-IDF NVS APIs.
class PreferencesConfigStore : public ConfigStore {
 public:
  Result load(DeviceConfig &config) override;
  Result save(const DeviceConfig &config) override;
};
