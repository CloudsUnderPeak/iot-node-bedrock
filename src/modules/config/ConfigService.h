#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "model/DeviceConfig.h"
#include "storage/PreferencesConfigStore.h"

enum class ConfigStartupState : uint8_t {
  Uninitialized,
  Persisted,
  FactoryDefaultsCreated,
  RecoveryDefaults,
};

const char *configStartupStateToString(ConfigStartupState state);
const char *configRecoveryReasonToString(ResultCode reason);

// Owns the active configuration and serializes persistence across HTTP and
// loop tasks. Callers receive snapshots instead of a shared mutable pointer.
class ConfigService {
 public:
  Result begin();
  DeviceConfig snapshot() const;
  Result commit(const DeviceConfig &updated);
  bool ready() const;
  ConfigStartupState startupState() const;
  ResultCode recoveryReason() const;

 private:
  PreferencesConfigStore store_;
  DeviceConfig active_{};
  mutable SemaphoreHandle_t mutex_ = nullptr;
  bool ready_ = false;
  ConfigStartupState startupState_ = ConfigStartupState::Uninitialized;
  ResultCode recoveryReason_ = ResultCode::Ok;

  bool lock() const;
  void unlock() const;
};
