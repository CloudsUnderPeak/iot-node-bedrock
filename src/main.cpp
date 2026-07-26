#include <Arduino.h>

#include "api/ApiRouter.h"
#include "modules/runtime/RuntimeActionScheduler.h"
#include "modules/auth/AuthService.h"
#include "modules/captive/CaptivePortalDnsService.h"
#include "modules/config/ConfigService.h"
#include "modules/config/storage/ArduinoPreferencesBackend.h"
#include "modules/config/storage/PreferencesConfigStore.h"
#include "modules/console/ConsoleShell.h"
#include "modules/http/ApiServer.h"
#include "modules/mdns/MdnsService.h"
#include "modules/storage/EmbeddedWebAssets.h"
#include "modules/storage/FlashStorage.h"
#include "modules/storage/StorageLifecycle.h"
#include "modules/storage/UserDataStorage.h"
#include "modules/wifi/WifiManager.h"
#include "modules/wifi/ArduinoWifiDriver.h"
#include "modules/wifi/WifiRadio.h"
#include "modules/wifi/WifiScanner.h"
#include "selftest/FirmwareSelfTest.h"

#ifndef STATUS_LED_PIN
#define STATUS_LED_PIN -1
#endif

namespace {
ArduinoPreferencesBackend configBackend;
PreferencesConfigStore configStore(configBackend);
ConfigService configService(configStore);
WifiRadio wifiRadio;
ArduinoWifiDriver wifiDriver;
ArduinoMonotonicClock monotonicClock;
WifiManager wifiManager;
WifiScanner wifiScanner;
EmbeddedWebAssets embeddedWebAssets;
FlashStorage flashStorage;
UserDataStorage userDataStorage;
StorageLifecycle storageLifecycle;
MdnsService mdnsService;
CaptivePortalDnsService captiveDnsService;
AuthService authService;
RuntimeActionScheduler runtimeActions;
ApiRouter apiRouter;
ApiServer apiServer;
ConsoleShell consoleShell;

bool configReady = false;
bool assetsReady = false;
bool flashStorageReady = false;
bool userDataReady = false;
bool authReady = false;
bool runtimeReady = false;
bool consoleReady = false;
uint32_t tick = 0;
uint32_t lastHeartbeatMs = 0;

const char *readyLabel(bool ready) {
  return ready ? "READY" : "FAIL";
}

bool wifiHealthy(const WifiStatus &status) {
  if (status.apState == WifiApState::Failed) return false;
  if (status.staState == WifiLinkState::Failed) {
    return status.apState == WifiApState::Active;
  }
  return true;
}

void printWifiStatus(const WifiStatus &status) {
  Serial.printf("wifi: mode=%s, sta_state=%s, sta_ip=%s, ap_ip=%s\n",
                wifiModeToString(status.mode),
                wifiLinkStateToString(status.staState),
                status.staIp.toString().c_str(),
                status.apIp.toString().c_str());
}

void printHeartbeatField(const char *name, const char *value) {
  Serial.print(", ");
  Serial.print(name);
  Serial.print('=');
  Serial.print(value);
}

void printHeartbeatField(const char *name, uint32_t value) {
  Serial.print(", ");
  Serial.print(name);
  Serial.print('=');
  Serial.print(value);
}

void printHeartbeat() {
  const WifiStatus status = wifiManager.status();
  const String captiveIp = captiveDnsService.running()
                               ? captiveDnsService.captiveIp().toString()
                               : String("disabled");
  const String staIp = status.staIp.toString();
  const String apIp = status.apIp.toString();

  Serial.print("alive tick=");
  Serial.print(tick++);
  printHeartbeatField("free_heap", ESP.getFreeHeap());
  printHeartbeatField("config", readyLabel(configReady));
  printHeartbeatField(
      "config_state",
      configStartupStateToString(configService.startupState()));
  printHeartbeatField(
      "config_recovery",
      configRecoveryReasonToString(configService.recoveryReason()));
  printHeartbeatField("wifi", readyLabel(wifiHealthy(status)));
  printHeartbeatField("http", readyLabel(apiServer.started()));
  printHeartbeatField("auth", readyLabel(authReady));
  printHeartbeatField("console", readyLabel(consoleReady));
  printHeartbeatField("captive_dns", captiveIp.c_str());
  printHeartbeatField("assets", readyLabel(assetsReady));
  printHeartbeatField("flash_layout", readyLabel(flashStorageReady));
  printHeartbeatField("userdata", readyLabel(userDataReady));
  printHeartbeatField(
      "mdns",
      mdnsService.running() ? mdnsService.hostName() : "disabled");
  printHeartbeatField("wifi_mode", wifiModeToString(status.mode));
  printHeartbeatField("sta_state", wifiLinkStateToString(status.staState));
  printHeartbeatField("sta_ip", staIp.c_str());
  printHeartbeatField("ap_ip", apIp.c_str());
  Serial.println();
}
}  // namespace

void setup() {
#if STATUS_LED_PIN >= 0
  pinMode(STATUS_LED_PIN, OUTPUT);
#endif

  // The default USB CDC receive queue is smaller than a valid serial API
  // request. Keep the transport queue aligned with ConsoleShell's parser.
  Serial.setRxBufferSize(ConsoleShell::kInputCapacity);
  Serial.begin(115200);
  delay(2000);
  Serial.println("ESP32 Wi-Fi setup firmware");
  Serial.printf("Chip model: %s, revision: %u, cores: %u\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores());
  Serial.printf("Flash: %u MB, free heap: %u bytes\n",
                ESP.getFlashChipSize() / (1024 * 1024), ESP.getFreeHeap());

  const Result storageLifecycleResult = storageLifecycle.begin(&userDataStorage);
  userDataReady = storageLifecycleResult.ok() && userDataStorage.mounted();
  Serial.printf("storage-lifecycle: start: %s (%u)\n",
                storageLifecycleResult.message,
                static_cast<unsigned>(storageLifecycleResult.code));

  const Result configResult = configService.begin();
  configReady = configResult.ok() && configService.ready();
  DeviceConfig config = configService.snapshot();
  Serial.printf("config: start: %s (%u), state=%s, recovery=%s, schema=%u, wifi_mode=%s, hostname=%s\n",
                configResult.message,
                static_cast<unsigned>(configResult.code),
                configStartupStateToString(configService.startupState()),
                configRecoveryReasonToString(configService.recoveryReason()),
                config.schemaVersion,
                wifiModeToString(config.wifiMode),
                config.hostname);

  const Result radioResult = wifiRadio.begin();
  const Result wifiManagerResult = radioResult.ok()
                                       ? wifiManager.begin(
                                             &wifiRadio, &wifiDriver, &monotonicClock)
                                       : radioResult;
  Serial.printf("wifi-radio: start: %s (%u)\n",
                wifiManagerResult.message,
                static_cast<unsigned>(wifiManagerResult.code));

#if ENABLE_CONFIG_STORE_SELF_TEST
  configReady = configReady && FirmwareSelfTest::runConfigStore(config);
  if (configReady) configReady = configService.commit(config).ok();
  Serial.printf("self-test config-store: %s\n", configReady ? "PASS" : "FAIL");
#endif

  WifiStatus wifiStatus{};
#if ENABLE_WIFI_MODE_SELF_TEST
  const bool wifiSelfTestPassed = FirmwareSelfTest::runWifiModes(config, wifiManager, wifiStatus);
  Serial.printf("self-test wifi-modes: %s\n", wifiSelfTestPassed ? "PASS" : "FAIL");
#else
  const Result wifiResult = configReady
                                ? wifiManager.apply(config, wifiStatus)
                                : invalidInput("config unavailable");
  Serial.printf("wifi: apply %s: %s (%u)\n",
                wifiModeToString(config.wifiMode),
                wifiResult.message,
                static_cast<unsigned>(wifiResult.code));
  printWifiStatus(wifiStatus);
#endif

  const Result assetsResult = embeddedWebAssets.begin();
  assetsReady = assetsResult.ok();
  Serial.printf("web-assets: start: %s (%u), files=%u, payload=%u\n",
                assetsResult.message,
                static_cast<unsigned>(assetsResult.code),
                static_cast<unsigned>(embeddedWebAssets.count()),
                static_cast<unsigned>(embeddedWebAssets.payloadBytes()));

  const Result flashStorageResult = flashStorage.begin(
      embeddedWebAssets.payloadBytes(), embeddedWebAssets.bundled());
  flashStorageReady = flashStorageResult.ok();
  const FlashStorageSnapshot flashSnapshot = flashStorage.snapshot();
  Serial.printf("flash-layout: start: %s (%u), total=%u, app_capacity=%u, firmware_image=%u, frontend=%u, app_available=%u\n",
                flashStorageResult.message,
                static_cast<unsigned>(flashStorageResult.code),
                static_cast<unsigned>(flashSnapshot.totalBytes),
                static_cast<unsigned>(flashSnapshot.app.totalBytes),
                static_cast<unsigned>(flashSnapshot.app.imageBytes),
                static_cast<unsigned>(flashSnapshot.app.frontendBytes),
                static_cast<unsigned>(flashSnapshot.app.availableBytes));

  const UploadCapacity uploadCapacity = userDataStorage.uploadCapacity();
  Serial.printf("userdata: mount: %s (%u), capacity=%u, used=%u, available=%u, max_upload=%u\n",
                storageLifecycleResult.message,
                static_cast<unsigned>(storageLifecycleResult.code),
                static_cast<unsigned>(uploadCapacity.totalBytes),
                static_cast<unsigned>(uploadCapacity.usedBytes),
                static_cast<unsigned>(uploadCapacity.availableBytes),
                static_cast<unsigned>(uploadCapacity.maxUploadBytes));

  const Result mdnsResult = mdnsService.begin(config, wifiStatus);
  Serial.printf("mdns: start: %s (%u), host=%s.local\n",
                mdnsResult.message,
                static_cast<unsigned>(mdnsResult.code),
                mdnsService.running() ? mdnsService.hostName() : "disabled");

  const Result captiveDnsResult = captiveDnsService.begin(wifiStatus);
  Serial.printf("captive-dns: start: %s (%u), ip=%s\n",
                captiveDnsResult.message,
                static_cast<unsigned>(captiveDnsResult.code),
                captiveDnsService.running() ? captiveDnsService.captiveIp().toString().c_str() : "disabled");

  const Result authResult = authService.begin(&configService);
  authReady = authResult.ok();
  Serial.printf("auth: start: %s (%u)\n",
                authResult.message, static_cast<unsigned>(authResult.code));

  const Result scannerResult = radioResult.ok()
                                   ? wifiScanner.begin(&wifiRadio)
                                   : radioResult;
  Serial.printf("wifi-scan: start: %s (%u)\n",
                scannerResult.message, static_cast<unsigned>(scannerResult.code));

  const Result runtimeResult = runtimeActions.begin(
      &configService, &wifiManager, &mdnsService, &captiveDnsService);
  runtimeReady = runtimeResult.ok();
  Serial.printf("runtime: start: %s (%u)\n",
                runtimeResult.message, static_cast<unsigned>(runtimeResult.code));

  const ApiRouterDeps routerDeps{
      configService,
      wifiManager,
      wifiScanner,
      embeddedWebAssets,
      flashStorage,
      userDataStorage,
      storageLifecycle,
      authService,
      runtimeActions,
  };
  const Result routerResult = apiRouter.begin(routerDeps);
  Serial.printf("api: start: %s (%u)\n",
                routerResult.message, static_cast<unsigned>(routerResult.code));

  const Result httpResult = apiServer.begin(&wifiManager, &embeddedWebAssets, &apiRouter);
  Serial.printf("http: start: %s (%u)\n",
                httpResult.message, static_cast<unsigned>(httpResult.code));

  const Result consoleResult = consoleShell.begin(
      &configService, &wifiManager, &wifiScanner,
      &flashStorage, &userDataStorage, &authService, &apiRouter);
  consoleReady = consoleResult.ok();
  Serial.printf("console: start: %s (%u), type help\n",
                consoleResult.message, static_cast<unsigned>(consoleResult.code));
}

void loop() {
#if STATUS_LED_PIN >= 0
  digitalWrite(STATUS_LED_PIN, tick & 1U);
#endif

  if (runtimeReady) runtimeActions.poll();

  const DeviceConfig config = configService.snapshot();
  if (configReady && wifiManager.poll(config)) {
    const WifiStatus status = wifiManager.status();
    mdnsService.restart(config, status);
    captiveDnsService.restart(status);
  }
  captiveDnsService.poll();
  if (consoleReady) consoleShell.poll();

  const uint32_t now = millis();
  if (now - lastHeartbeatMs >= 1000U) {
    lastHeartbeatMs = now;
    printHeartbeat();
  }
  delay(10);
}
