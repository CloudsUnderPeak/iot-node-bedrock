#pragma once

#include "alive/AliveEndpoints.h"
#include "auth/AuthEndpoints.h"
#include "shared/ApiTypes.h"
#include "storage/UserFileEndpoints.h"
#include "system/SystemEndpoints.h"
#include "wifi/WifiEndpoints.h"
#include "modules/auth/AuthService.h"
#include "modules/config/ConfigService.h"
#include "modules/runtime/RuntimeActionScheduler.h"
#include "modules/storage/EmbeddedWebAssets.h"
#include "modules/storage/FlashStorage.h"
#include "modules/storage/StorageLifecycle.h"
#include "modules/storage/UserDataStorage.h"
#include "modules/storage/UserFilePolicy.h"
#include "modules/wifi/WifiManager.h"
#include "modules/wifi/WifiScanner.h"

struct ApiRouterDeps {
  ConfigService &configService;
  WifiManager &wifiManager;
  WifiScanner &wifiScanner;
  const EmbeddedWebAssets &embeddedWebAssets;
  const FlashStorage &flashStorage;
  UserDataStorage &userData;
  StorageLifecycle &storageLifecycle;
  AuthService &authService;
  RuntimeActionScheduler &runtime;
};

// Lists every REST/serial URL and delegates directly to the matching endpoint.
class ApiRouter {
 public:
  enum class HttpBinding : uint8_t {
    NoBody,
    JsonBody,
    Query,
    RawUpload,
    RawDownload,
  };

  struct RouteInfo {
    Api::Method method = Api::Method::Get;
    const char *path = "";
    HttpBinding httpBinding = HttpBinding::NoBody;
    bool authRequired = true;
  };

  struct FileUploadStart {
    bool ready = false;
    uint32_t sessionId = 0;
    size_t maxUploadBytes = 0;
    Api::Response response;
  };

  struct FileDownloadStart {
    bool ready = false;
    uint32_t sessionId = 0;
    size_t fileSize = 0;
    size_t rangeStart = 0;
    size_t contentLength = 0;
    bool partial = false;
    Api::Response response;
  };

  Result begin(const ApiRouterDeps &deps);
  Api::Response dispatch(const Api::Request &request);
  static size_t routeCount();
  static bool routeInfo(size_t index, RouteInfo &info);
  FileUploadStart prepareFileUpload(const String &token,
                                    const char *path,
                                    size_t contentLength);
  Api::Response writeFileUpload(uint32_t sessionId,
                                size_t index,
                                const uint8_t *data,
                                size_t length);
  Api::Response finishFileUpload(uint32_t sessionId, const char *path);
  void abortFileUpload(uint32_t sessionId);
  FileDownloadStart prepareFileDownload(const String &token,
                                        const char *path,
                                        const char *rangeHeader);
  UserDataReadResult readFileDownload(uint32_t sessionId,
                                      uint8_t *buffer,
                                      size_t bufferLength);
  void finishFileDownload(uint32_t sessionId);

 private:
  enum class RouteAccess : uint8_t {
    Protected,
    Public,
  };

  using RouteHandler = Api::Response (ApiRouter::*)(const Api::Request &);

  struct Route {
    Api::Method method;
    const char *path;
    RouteHandler handler;
    HttpBinding httpBinding = HttpBinding::NoBody;
    RouteAccess access = RouteAccess::Protected;
  };

  struct StreamingFileRequest {
    bool ready = false;
    char name[UserFilePolicy::kMaxFilenameBytes + 1]{};
    Api::Response response;
  };

  ConfigService *configService_ = nullptr;
  const EmbeddedWebAssets *embeddedWebAssets_ = nullptr;
  const FlashStorage *flashStorage_ = nullptr;
  UserDataStorage *userData_ = nullptr;
  AuthService *authService_ = nullptr;
  AuthEndpoints authEndpoints_;
  WifiEndpoints wifiEndpoints_;
  SystemEndpoints systemEndpoints_;

  static const Route kRoutes_[];

  bool authorized(const Api::Request &request) const;
  bool authorized(const String &token) const;
  Api::Response handleAlive(const Api::Request &request);
  Api::Response handleDevice(const Api::Request &request);
  Api::Response handleWeb(const Api::Request &request);
  Api::Response handleStorage(const Api::Request &request);
  Api::Response handleFileList(const Api::Request &request);
  Api::Response handleAuthInfo(const Api::Request &request);
  Api::Response handleAuthLogin(const Api::Request &request);
  Api::Response handleAuthVerify(const Api::Request &request);
  Api::Response handleAuthSession(const Api::Request &request);
  Api::Response handleAuthLogout(const Api::Request &request);
  Api::Response handleAuthPassword(const Api::Request &request);
  Api::Response handleWifiGet(const Api::Request &request);
  Api::Response handleWifiUpdate(const Api::Request &request);
  Api::Response handleWifiScan(const Api::Request &request);
  Api::Response handleWifiConnect(const Api::Request &request);
  Api::Response handleWifiConnectionStatus(const Api::Request &request);
  Api::Response handleWifiReconnect(const Api::Request &request);
  Api::Response handleSystemUpdate(const Api::Request &request);
  Api::Response handleSystemResetAll(const Api::Request &request);
  Api::Response handleSystemResetSettings(const Api::Request &request);
  Api::Response handleSystemResetData(const Api::Request &request);
  StreamingFileRequest prepareStreamingFileRequest(
      const String &token,
      const char *path) const;
  static Api::Response fileStorageError(
      const UserDataFileResult &result,
      size_t detailBytes = 0);
  static bool fileNameFromPath(const char *path,
                               char *name,
                               size_t nameSize);
  Api::Response unauthorized() const;
};
