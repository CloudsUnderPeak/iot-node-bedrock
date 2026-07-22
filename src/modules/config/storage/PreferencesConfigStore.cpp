#include "PreferencesConfigStore.h"

#include <cstring>
#include <nvs.h>
#include <nvs_flash.h>

#include "ConfigSchema.h"

namespace {
constexpr const char *kPartitionLabel = "user_nvs";
constexpr const char *kSlotNamespaces[] = {"devcfg_a", "devcfg_b"};
constexpr const char *kMetaNamespace = "devcfg_meta";
constexpr const char *kActiveSlotKey = "active";

constexpr const char *kSchemaKey = "schema";
constexpr const char *kWifiModeKey = "wifi_mode";
constexpr const char *kHostnameKey = "hostname";
constexpr const char *kStaSsidKey = "sta_ssid";
constexpr const char *kStaPassKey = "sta_pass";
constexpr const char *kStaSecurityKey = "sta_sec";
constexpr const char *kStaIpModeKey = "sta_ipmode";
constexpr const char *kStaIpAddressKey = "sta_addr";
constexpr const char *kStaIpGatewayKey = "sta_gw";
constexpr const char *kStaIpNetmaskKey = "sta_mask";
constexpr const char *kStaDns1Key = "sta_dns1";
constexpr const char *kStaDns2Key = "sta_dns2";
constexpr const char *kApSsidKey = "ap_ssid";
constexpr const char *kApPassEnabledKey = "ap_pass_on";
constexpr const char *kApIpModeKey = "ap_ipmode";
constexpr const char *kApIpAddressKey = "ap_addr";
constexpr const char *kApIpNetmaskKey = "ap_mask";
constexpr const char *kFallbackToApKey = "fb_ap";
constexpr const char *kAdminUserKey = "admin_user";
constexpr const char *kAdminPassKey = "admin_pass";

enum class NamespaceState {
  Exists,
  Missing,
  StorageError,
};

NamespaceState inspectNamespace(const char *name) {
  if (nvs_flash_init_partition(kPartitionLabel) != ESP_OK) {
    return NamespaceState::StorageError;
  }

  nvs_handle_t handle = 0;
  const esp_err_t openResult =
      nvs_open_from_partition(kPartitionLabel, name, NVS_READONLY, &handle);
  if (openResult == ESP_ERR_NVS_NOT_FOUND) {
    return NamespaceState::Missing;
  }
  if (openResult != ESP_OK) {
    return NamespaceState::StorageError;
  }
  nvs_close(handle);
  return NamespaceState::Exists;
}

bool readRequiredString(Preferences &prefs, const char *key, char *target, size_t targetSize) {
  if (!prefs.isKey(key)) {
    return false;
  }
  const String value = prefs.getString(key, "");
  if (value.length() >= targetSize) {
    return false;
  }
  strlcpy(target, value.c_str(), targetSize);
  return true;
}

bool hasAllScalarKeys(Preferences &prefs) {
  return prefs.isKey(kWifiModeKey) &&
         prefs.isKey(kStaSecurityKey) &&
         prefs.isKey(kStaIpModeKey) &&
         prefs.isKey(kApPassEnabledKey) &&
         prefs.isKey(kApIpModeKey) &&
         prefs.isKey(kFallbackToApKey);
}

Result loadSlot(uint8_t slot, DeviceConfig &config) {
  const NamespaceState namespaceState = inspectNamespace(kSlotNamespaces[slot]);
  if (namespaceState == NamespaceState::Missing) {
    return notFound("config slot is empty");
  }
  if (namespaceState == NamespaceState::StorageError) {
    return storageError("failed to inspect config slot");
  }

  Preferences prefs;
  if (!prefs.begin(kSlotNamespaces[slot], true, kPartitionLabel)) {
    return storageError("failed to open config slot for read");
  }
  if (!prefs.isKey(kSchemaKey)) {
    prefs.end();
    return notFound("config slot is empty");
  }

  const uint16_t storedSchema = prefs.getUShort(kSchemaKey, 0);
  if (storedSchema != kDeviceConfigSchemaVersion) {
    prefs.end();
    return unsupported("unsupported config schema; preserved without overwrite");
  }
  if (!hasAllScalarKeys(prefs)) {
    prefs.end();
    return storageError("config slot is incomplete");
  }

  DeviceConfig loaded = defaultDeviceConfig();
  loaded.schemaVersion = storedSchema;
  loaded.wifiMode = static_cast<WifiMode>(prefs.getUChar(kWifiModeKey));
  loaded.staSecurity = static_cast<StaSecurity>(prefs.getUChar(kStaSecurityKey));
  loaded.staIpMode = static_cast<StaIpMode>(prefs.getUChar(kStaIpModeKey));
  loaded.apPasswordEnabled = prefs.getBool(kApPassEnabledKey);
  loaded.apIpMode = static_cast<ApIpMode>(prefs.getUChar(kApIpModeKey));
  loaded.fallbackToAp = prefs.getBool(kFallbackToApKey);

  const bool stringsLoaded =
      readRequiredString(prefs, kHostnameKey, loaded.hostname, sizeof(loaded.hostname)) &&
      readRequiredString(prefs, kStaSsidKey, loaded.staSsid, sizeof(loaded.staSsid)) &&
      readRequiredString(prefs, kStaPassKey, loaded.staPassword, sizeof(loaded.staPassword)) &&
      readRequiredString(prefs, kStaIpAddressKey, loaded.staIpAddress, sizeof(loaded.staIpAddress)) &&
      readRequiredString(prefs, kStaIpGatewayKey, loaded.staIpGateway, sizeof(loaded.staIpGateway)) &&
      readRequiredString(prefs, kStaIpNetmaskKey, loaded.staIpNetmask, sizeof(loaded.staIpNetmask)) &&
      readRequiredString(prefs, kStaDns1Key, loaded.staDns1, sizeof(loaded.staDns1)) &&
      readRequiredString(prefs, kStaDns2Key, loaded.staDns2, sizeof(loaded.staDns2)) &&
      readRequiredString(prefs, kApSsidKey, loaded.apSsid, sizeof(loaded.apSsid)) &&
      readRequiredString(prefs, kApIpAddressKey, loaded.apIpAddress, sizeof(loaded.apIpAddress)) &&
      readRequiredString(prefs, kApIpNetmaskKey, loaded.apIpNetmask, sizeof(loaded.apIpNetmask)) &&
      readRequiredString(prefs, kAdminUserKey, loaded.adminUsername, sizeof(loaded.adminUsername)) &&
      readRequiredString(prefs, kAdminPassKey, loaded.adminPassword, sizeof(loaded.adminPassword));
  prefs.end();

  if (!stringsLoaded) {
    return storageError("config slot has invalid strings");
  }
  const Result validation = validateDeviceConfig(loaded);
  if (!validation.ok()) {
    return validation;
  }
  config = loaded;
  return okResult();
}

bool putString(Preferences &prefs, const char *key, const char *value) {
  prefs.putString(key, value);
  return prefs.isKey(key) && prefs.getString(key, "") == value;
}

bool writeSlot(uint8_t slot, const DeviceConfig &config) {
  Preferences prefs;
  if (!prefs.begin(kSlotNamespaces[slot], false, kPartitionLabel)) {
    return false;
  }

  bool saved = prefs.clear();
  saved = saved && prefs.putUChar(kWifiModeKey, static_cast<uint8_t>(config.wifiMode)) > 0;
  saved = saved && putString(prefs, kHostnameKey, config.hostname);
  saved = saved && putString(prefs, kStaSsidKey, config.staSsid);
  saved = saved && putString(prefs, kStaPassKey, config.staPassword);
  saved = saved && prefs.putUChar(kStaSecurityKey, static_cast<uint8_t>(config.staSecurity)) > 0;
  saved = saved && prefs.putUChar(kStaIpModeKey, static_cast<uint8_t>(config.staIpMode)) > 0;
  saved = saved && putString(prefs, kStaIpAddressKey, config.staIpAddress);
  saved = saved && putString(prefs, kStaIpGatewayKey, config.staIpGateway);
  saved = saved && putString(prefs, kStaIpNetmaskKey, config.staIpNetmask);
  saved = saved && putString(prefs, kStaDns1Key, config.staDns1);
  saved = saved && putString(prefs, kStaDns2Key, config.staDns2);
  saved = saved && putString(prefs, kApSsidKey, config.apSsid);
  saved = saved && prefs.putBool(kApPassEnabledKey, config.apPasswordEnabled) > 0;
  saved = saved && prefs.putUChar(kApIpModeKey, static_cast<uint8_t>(config.apIpMode)) > 0;
  saved = saved && putString(prefs, kApIpAddressKey, config.apIpAddress);
  saved = saved && putString(prefs, kApIpNetmaskKey, config.apIpNetmask);
  saved = saved && prefs.putBool(kFallbackToApKey, config.fallbackToAp) > 0;
  saved = saved && putString(prefs, kAdminUserKey, config.adminUsername);
  saved = saved && putString(prefs, kAdminPassKey, config.adminPassword);
  // Schema is the commit marker inside a slot and is always written last.
  saved = saved && prefs.putUShort(kSchemaKey, kDeviceConfigSchemaVersion) > 0;
  prefs.end();
  return saved;
}

bool configsEqual(const DeviceConfig &left, const DeviceConfig &right) {
  return left.schemaVersion == right.schemaVersion &&
         left.wifiMode == right.wifiMode &&
         strcmp(left.hostname, right.hostname) == 0 &&
         strcmp(left.staSsid, right.staSsid) == 0 &&
         strcmp(left.staPassword, right.staPassword) == 0 &&
         left.staSecurity == right.staSecurity &&
         left.staIpMode == right.staIpMode &&
         strcmp(left.staIpAddress, right.staIpAddress) == 0 &&
         strcmp(left.staIpGateway, right.staIpGateway) == 0 &&
         strcmp(left.staIpNetmask, right.staIpNetmask) == 0 &&
         strcmp(left.staDns1, right.staDns1) == 0 &&
         strcmp(left.staDns2, right.staDns2) == 0 &&
         strcmp(left.apSsid, right.apSsid) == 0 &&
         left.apPasswordEnabled == right.apPasswordEnabled &&
         left.apIpMode == right.apIpMode &&
         strcmp(left.apIpAddress, right.apIpAddress) == 0 &&
         strcmp(left.apIpNetmask, right.apIpNetmask) == 0 &&
         left.fallbackToAp == right.fallbackToAp &&
         strcmp(left.adminUsername, right.adminUsername) == 0 &&
         strcmp(left.adminPassword, right.adminPassword) == 0;
}

bool readActiveSlot(uint8_t &slot) {
  if (inspectNamespace(kMetaNamespace) != NamespaceState::Exists) {
    return false;
  }

  Preferences prefs;
  if (!prefs.begin(kMetaNamespace, true, kPartitionLabel)) {
    return false;
  }
  const bool found = prefs.isKey(kActiveSlotKey);
  if (found) {
    slot = prefs.getUChar(kActiveSlotKey, 0xff);
  }
  prefs.end();
  return found && slot < 2;
}

bool writeActiveSlot(uint8_t slot) {
  Preferences prefs;
  if (!prefs.begin(kMetaNamespace, false, kPartitionLabel)) {
    return false;
  }
  const bool saved = prefs.putUChar(kActiveSlotKey, slot) > 0;
  prefs.end();
  return saved;
}

}  // namespace

Result PreferencesConfigStore::load(DeviceConfig &config) {
  uint8_t activeSlot = 0;
  const bool hasActiveSlot = readActiveSlot(activeSlot);
  bool sawUnsupported = false;
  bool sawCorruption = false;
  if (hasActiveSlot) {
    const Result activeResult = loadSlot(activeSlot, config);
    if (activeResult.ok()) {
      return activeResult;
    }
    sawUnsupported = activeResult.code == ResultCode::Unsupported;
    sawCorruption = activeResult.code != ResultCode::NotFound &&
                    activeResult.code != ResultCode::Unsupported;
  }

  for (uint8_t slot = 0; slot < 2; ++slot) {
    if (hasActiveSlot && slot == activeSlot) {
      continue;
    }
    const Result result = loadSlot(slot, config);
    if (result.ok()) {
      writeActiveSlot(slot);
      return result;
    }
    sawUnsupported = sawUnsupported || result.code == ResultCode::Unsupported;
    sawCorruption = sawCorruption || (result.code != ResultCode::NotFound && result.code != ResultCode::Unsupported);
  }

  if (sawUnsupported) {
    return unsupported("unsupported config schema; preserved without overwrite");
  }
  if (sawCorruption) {
    return storageError("no valid config slot");
  }
  return notFound("config is missing");
}

Result PreferencesConfigStore::save(const DeviceConfig &config) {
  const Result validation = validateDeviceConfig(config);
  if (!validation.ok()) {
    return validation;
  }

  uint8_t activeSlot = 0;
  const bool hasActiveSlot = readActiveSlot(activeSlot);
  const uint8_t targetSlot = hasActiveSlot ? static_cast<uint8_t>(1U - activeSlot) : 0;
  if (!writeSlot(targetSlot, config)) {
    return storageError("failed to save config values");
  }

  DeviceConfig verified{};
  const Result verifyResult = loadSlot(targetSlot, verified);
  if (!verifyResult.ok() || !configsEqual(config, verified)) {
    return storageError("failed to verify saved config values");
  }
  if (!writeActiveSlot(targetSlot)) {
    return storageError("failed to commit config slot");
  }
  return okResult();
}
