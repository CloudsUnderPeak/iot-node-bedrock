#include "ConfigService.h"

const char *configStartupStateToString(ConfigStartupState state) {
  switch (state) {
    case ConfigStartupState::Uninitialized: return "uninitialized";
    case ConfigStartupState::Persisted: return "persisted";
    case ConfigStartupState::FactoryDefaultsCreated: return "factory_defaults_created";
    case ConfigStartupState::RecoveryDefaults: return "recovery_defaults";
  }
  return "unknown";
}

const char *configRecoveryReasonToString(ResultCode reason) {
  switch (reason) {
    case ResultCode::Ok: return "none";
    case ResultCode::Unsupported: return "unsupported_schema";
    case ResultCode::StorageError: return "storage_error";
    case ResultCode::NotFound: return "not_found";
    default: return "invalid_persisted_config";
  }
}

Result ConfigService::begin() {
  if (mutex_ == nullptr) {
    mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == nullptr) {
      return outOfSpace("failed to create config mutex");
    }
  }

  DeviceConfig loaded{};
  const Result loadResult = store_.load(loaded);
  if (loadResult.ok()) {
    active_ = loaded;
    ready_ = true;
    startupState_ = ConfigStartupState::Persisted;
    recoveryReason_ = ResultCode::Ok;
    return okResult();
  }

  loaded = defaultDeviceConfig();
  if (loadResult.code == ResultCode::NotFound) {
    const Result saveResult = store_.save(loaded);
    if (!saveResult.ok()) {
      return saveResult;
    }
    startupState_ = ConfigStartupState::FactoryDefaultsCreated;
    recoveryReason_ = ResultCode::Ok;
  } else {
    startupState_ = ConfigStartupState::RecoveryDefaults;
    recoveryReason_ = loadResult.code;
  }
  // Unsupported or damaged persisted data is preserved. Recovery defaults are
  // used in RAM so the setup AP remains reachable.
  active_ = loaded;
  ready_ = true;
  return okResult();
}

DeviceConfig ConfigService::snapshot() const {
  DeviceConfig copy{};
  if (!lock()) {
    return copy;
  }
  copy = active_;
  unlock();
  return copy;
}

Result ConfigService::commit(const DeviceConfig &updated) {
  const Result validation = validateDeviceConfig(updated);
  if (!validation.ok()) {
    return validation;
  }
  if (!lock()) {
    return storageError("config service unavailable");
  }
  const Result saveResult = store_.save(updated);
  if (saveResult.ok()) {
    active_ = updated;
    ready_ = true;
  }
  unlock();
  return saveResult;
}

bool ConfigService::ready() const {
  return ready_;
}

ConfigStartupState ConfigService::startupState() const {
  return startupState_;
}

ResultCode ConfigService::recoveryReason() const {
  return recoveryReason_;
}

bool ConfigService::lock() const {
  return mutex_ != nullptr && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE;
}

void ConfigService::unlock() const {
  xSemaphoreGive(mutex_);
}
