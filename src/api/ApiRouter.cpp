#include "ApiRouter.h"

#include "device/DeviceEndpoints.h"
#include "shared/ApiResponse.h"
#include "storage/StorageEndpoints.h"
#include "web/WebEndpoints.h"
#include <cstring>

const ApiRouter::Route ApiRouter::kRoutes_[] = {
    {Api::Method::Get, "/api/alive", &ApiRouter::handleAlive,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Get, "/api/device", &ApiRouter::handleDevice,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Get, "/api/web", &ApiRouter::handleWeb,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Get, "/api/storage", &ApiRouter::handleStorage,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Get, "/api/storage/files", &ApiRouter::handleFileList,
     HttpBinding::Query},
    {Api::Method::Get, "/api/auth", &ApiRouter::handleAuthInfo,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Post, "/api/auth/login", &ApiRouter::handleAuthLogin,
     HttpBinding::JsonBody, RouteAccess::Public},
    {Api::Method::Post, "/api/auth/verify", &ApiRouter::handleAuthVerify,
     HttpBinding::JsonBody, RouteAccess::Public},
    {Api::Method::Get, "/api/auth/session", &ApiRouter::handleAuthSession},
    {Api::Method::Post, "/api/auth/logout", &ApiRouter::handleAuthLogout},
    {Api::Method::Put, "/api/auth/password", &ApiRouter::handleAuthPassword,
     HttpBinding::JsonBody},
    {Api::Method::Get, "/api/wifi", &ApiRouter::handleWifiGet,
     HttpBinding::NoBody, RouteAccess::Public},
    {Api::Method::Put, "/api/wifi", &ApiRouter::handleWifiUpdate,
     HttpBinding::JsonBody},
    {Api::Method::Get, "/api/wifi/scan", &ApiRouter::handleWifiScan},
    {Api::Method::Post, "/api/wifi/connect", &ApiRouter::handleWifiConnect,
     HttpBinding::JsonBody},
    {Api::Method::Get, "/api/wifi/connect", &ApiRouter::handleWifiConnectionStatus},
    {Api::Method::Post, "/api/wifi/reconnect", &ApiRouter::handleWifiReconnect},
    {Api::Method::Put, "/api/system", &ApiRouter::handleSystemUpdate,
     HttpBinding::JsonBody},
    {Api::Method::Post, "/api/system/reset", &ApiRouter::handleSystemResetAll},
    {Api::Method::Post, "/api/system/reset/settings", &ApiRouter::handleSystemResetSettings},
    {Api::Method::Post, "/api/system/reset/data", &ApiRouter::handleSystemResetData},
};

Result ApiRouter::begin(const ApiRouterDeps &deps) {
  configService_ = &deps.configService;
  embeddedWebAssets_ = &deps.embeddedWebAssets;
  flashStorage_ = &deps.flashStorage;
  userData_ = &deps.userData;
  authService_ = &deps.authService;

  Result result = authEndpoints_.begin(
      &deps.configService, &deps.authService, &deps.runtime);
  if (!result.ok()) return result;
  result = wifiEndpoints_.begin(
      &deps.configService,
      &deps.wifiManager,
      &deps.wifiScanner,
      &deps.runtime);
  if (!result.ok()) return result;
  return systemEndpoints_.begin(
      &deps.configService, &deps.storageLifecycle, &deps.runtime);
}

Api::Response ApiRouter::dispatch(const Api::Request &request) {
  // Dynamic file routes remain explicit because HTTP GET/PUT use streaming
  // sessions while serial GET/PUT are rejected after authorization.
  char fileName[UserFilePolicy::kMaxFilenameBytes + 1]{};
  if ((request.method == Api::Method::Get ||
       request.method == Api::Method::Put ||
       request.method == Api::Method::Delete) &&
      fileNameFromPath(request.path, fileName, sizeof(fileName))) {
    if (!authorized(request)) {
      return unauthorized();
    }
    if (request.method == Api::Method::Get ||
        request.method == Api::Method::Put) {
      return request.transport == Api::Transport::Serial
                 ? UserFileEndpoints::transportUnsupported()
                 : Api::problem(404, "not_found", "not found");
    }
    return UserFileEndpoints::remove(request, fileName, *userData_);
  }

  for (const Route &route : kRoutes_) {
    if (!request.matches(route.method, route.path)) continue;
    if (route.access == RouteAccess::Protected) {
      if (!authorized(request)) {
        return unauthorized();
      }
    }
    return (this->*route.handler)(request);
  }

  return Api::problem(404, "not_found", "not found");
}

size_t ApiRouter::routeCount() {
  return sizeof(kRoutes_) / sizeof(kRoutes_[0]);
}

bool ApiRouter::routeInfo(size_t index, RouteInfo &info) {
  if (index >= routeCount()) return false;
  const Route &route = kRoutes_[index];
  info.method = route.method;
  info.path = route.path;
  info.httpBinding = route.httpBinding;
  info.authRequired = route.access == RouteAccess::Protected;
  return true;
}

bool ApiRouter::authorized(const Api::Request &request) const {
  return authorized(request.token);
}

bool ApiRouter::authorized(const String &token) const {
  return token.length() > 0 && authService_->tokenValid(token);
}

Api::Response ApiRouter::unauthorized() const {
  return Api::unauthorized();
}

Api::Response ApiRouter::handleAlive(const Api::Request &) {
  return AliveEndpoints::get();
}

Api::Response ApiRouter::handleDevice(const Api::Request &) {
  return DeviceEndpoints::get(*configService_);
}

Api::Response ApiRouter::handleWeb(const Api::Request &) {
  return WebEndpoints::get(*embeddedWebAssets_);
}

Api::Response ApiRouter::handleStorage(const Api::Request &) {
  return StorageEndpoints::get(*flashStorage_, *userData_);
}

Api::Response ApiRouter::handleFileList(const Api::Request &request) {
  return UserFileEndpoints::list(request, *userData_);
}

Api::Response ApiRouter::handleAuthInfo(const Api::Request &) {
  return authEndpoints_.info();
}

Api::Response ApiRouter::handleAuthLogin(const Api::Request &request) {
  return authEndpoints_.login(request);
}

Api::Response ApiRouter::handleAuthVerify(const Api::Request &request) {
  return authEndpoints_.verify(request);
}

Api::Response ApiRouter::handleAuthSession(const Api::Request &) {
  return authEndpoints_.session();
}

Api::Response ApiRouter::handleAuthLogout(const Api::Request &) {
  return authEndpoints_.logout();
}

Api::Response ApiRouter::handleAuthPassword(const Api::Request &request) {
  return authEndpoints_.updatePassword(request);
}

Api::Response ApiRouter::handleWifiGet(const Api::Request &) {
  return wifiEndpoints_.get();
}

Api::Response ApiRouter::handleWifiUpdate(const Api::Request &request) {
  return wifiEndpoints_.update(request);
}

Api::Response ApiRouter::handleWifiScan(const Api::Request &) {
  return wifiEndpoints_.scan();
}

Api::Response ApiRouter::handleWifiConnect(const Api::Request &request) {
  return wifiEndpoints_.connect(request);
}

Api::Response ApiRouter::handleWifiConnectionStatus(const Api::Request &) {
  return wifiEndpoints_.connectionStatus();
}

Api::Response ApiRouter::handleWifiReconnect(const Api::Request &) {
  return wifiEndpoints_.reconnect();
}

Api::Response ApiRouter::handleSystemUpdate(const Api::Request &request) {
  return systemEndpoints_.update(request);
}

Api::Response ApiRouter::handleSystemResetAll(const Api::Request &) {
  return systemEndpoints_.reset(StorageResetScope::All);
}

Api::Response ApiRouter::handleSystemResetSettings(const Api::Request &) {
  return systemEndpoints_.reset(StorageResetScope::Settings);
}

Api::Response ApiRouter::handleSystemResetData(const Api::Request &) {
  return systemEndpoints_.reset(StorageResetScope::Data);
}

ApiRouter::FileUploadStart ApiRouter::prepareFileUpload(
    const String &token,
    const char *path,
    size_t contentLength) {
  FileUploadStart start;
  const StreamingFileRequest request =
      prepareStreamingFileRequest(token, path);
  if (!request.ready) {
    start.response = request.response;
    return start;
  }
  const UserDataUploadBegin storageStart =
      userData_->beginUpload(request.name, contentLength);
  start.maxUploadBytes = storageStart.maxUploadBytes;
  if (!storageStart.result.ok()) {
    start.response = fileStorageError(
        storageStart.result, storageStart.maxUploadBytes);
    return start;
  }
  start.ready = true;
  start.sessionId = storageStart.sessionId;
  start.response = Api::ok("{}");
  return start;
}

Api::Response ApiRouter::writeFileUpload(uint32_t sessionId,
                                         size_t index,
                                         const uint8_t *data,
                                         size_t length) {
  const UserDataFileResult result = userData_->writeUpload(
      sessionId, index, data, length);
  return UserFileEndpoints::fromStorageResult(result);
}

Api::Response ApiRouter::finishFileUpload(uint32_t sessionId,
                                          const char *path) {
  char name[UserFilePolicy::kMaxFilenameBytes + 1]{};
  if (!fileNameFromPath(path, name, sizeof(name))) {
    userData_->abortUpload(sessionId);
    return Api::problem(404, "not_found", "not found");
  }
  return UserFileEndpoints::uploadCommitted(
      name, userData_->finishUpload(sessionId));
}

void ApiRouter::abortFileUpload(uint32_t sessionId) {
  userData_->abortUpload(sessionId);
}

ApiRouter::FileDownloadStart ApiRouter::prepareFileDownload(
    const String &token,
    const char *path,
    const char *rangeHeader) {
  FileDownloadStart start;
  const StreamingFileRequest request =
      prepareStreamingFileRequest(token, path);
  if (!request.ready) {
    start.response = request.response;
    return start;
  }
  const UserDataDownloadBegin storageStart =
      userData_->beginDownload(request.name, rangeHeader);
  start.fileSize = storageStart.fileSize;
  if (!storageStart.result.ok()) {
    start.response = fileStorageError(
        storageStart.result, storageStart.fileSize);
    return start;
  }
  start.ready = true;
  start.sessionId = storageStart.sessionId;
  start.rangeStart = storageStart.rangeStart;
  start.contentLength = storageStart.contentLength;
  start.partial = storageStart.partial;
  start.response = Api::ok("{}");
  return start;
}

UserDataReadResult ApiRouter::readFileDownload(uint32_t sessionId,
                                               uint8_t *buffer,
                                               size_t bufferLength) {
  return userData_->readDownload(sessionId, buffer, bufferLength);
}

void ApiRouter::finishFileDownload(uint32_t sessionId) {
  userData_->finishDownload(sessionId);
}

ApiRouter::StreamingFileRequest ApiRouter::prepareStreamingFileRequest(
    const String &token,
    const char *path) const {
  StreamingFileRequest request;
  if (!authorized(token)) {
    request.response = unauthorized();
    return request;
  }
  if (!fileNameFromPath(path, request.name, sizeof(request.name))) {
    request.response = Api::problem(404, "not_found", "not found");
    return request;
  }
  request.ready = true;
  request.response = Api::ok("{}");
  return request;
}

Api::Response ApiRouter::fileStorageError(
    const UserDataFileResult &result,
    size_t detailBytes) {
  return UserFileEndpoints::fromStorageResult(result, detailBytes);
}

bool ApiRouter::fileNameFromPath(const char *path,
                                 char *name,
                                 size_t nameSize) {
  constexpr const char *kPrefix = "/api/storage/files/";
  const size_t prefixLength = strlen(kPrefix);
  if (path == nullptr || name == nullptr || strncmp(path, kPrefix, prefixLength) != 0) {
    return false;
  }
  const char *candidate = path + prefixLength;
  if (candidate[0] == '\0' || strchr(candidate, '/') != nullptr ||
      !UserFilePolicy::validPublicName(candidate) || strlen(candidate) >= nameSize) {
    return false;
  }
  strlcpy(name, candidate, nameSize);
  return true;
}
