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

  bool authorized(const Api::Request &request) const;
  bool authorized(const String &token) const;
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
