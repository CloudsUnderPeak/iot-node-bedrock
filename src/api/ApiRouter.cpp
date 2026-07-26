#include "ApiRouter.h"

#include "device/DeviceEndpoints.h"
#include "shared/ApiResponse.h"
#include "storage/StorageEndpoints.h"
#include "web/WebEndpoints.h"
#include <cstring>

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
  // /api/alive
  if (request.matches(Api::Method::Get, "/api/alive")) {
    return AliveEndpoints::get();
  }

  // /api/device
  if (request.matches(Api::Method::Get, "/api/device")) {
    return DeviceEndpoints::get(*configService_);
  }

  // /api/web
  if (request.matches(Api::Method::Get, "/api/web")) {
    return WebEndpoints::get(*embeddedWebAssets_);
  }

  // /api/storage
  if (request.matches(Api::Method::Get, "/api/storage")) {
    return StorageEndpoints::get(*flashStorage_, *userData_);
  }
  if (request.matches(Api::Method::Get, "/api/storage/files")) {
    return authorized(request)
               ? UserFileEndpoints::list(request, *userData_)
               : unauthorized();
  }

  char fileName[UserFilePolicy::kMaxFilenameBytes + 1]{};
  if (fileNameFromPath(request.path, fileName, sizeof(fileName))) {
    if (request.method == Api::Method::Get || request.method == Api::Method::Put) {
      if (!authorized(request)) {
        return unauthorized();
      }
      return request.transport == Api::Transport::Serial
                 ? UserFileEndpoints::transportUnsupported()
                 : Api::problem(404, "not_found", "not found");
    }
    if (request.method == Api::Method::Delete) {
      return authorized(request)
                 ? UserFileEndpoints::remove(request, fileName, *userData_)
                 : unauthorized();
    }
  }

  // /api/auth and /api/auth/*
  if (request.matches(Api::Method::Get, "/api/auth")) {
    return authEndpoints_.info();
  }
  if (request.matches(Api::Method::Post, "/api/auth/login")) {
    return authEndpoints_.login(request);
  }
  if (request.matches(Api::Method::Post, "/api/auth/verify")) {
    return authEndpoints_.verify(request);
  }
  if (request.matches(Api::Method::Get, "/api/auth/session")) {
    return authorized(request) ? authEndpoints_.session() : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/auth/logout")) {
    return authorized(request) ? authEndpoints_.logout() : unauthorized();
  }
  if (request.matches(Api::Method::Put, "/api/auth/password")) {
    return authorized(request) ? authEndpoints_.updatePassword(request) : unauthorized();
  }

  // /api/wifi and /api/wifi/*
  if (request.matches(Api::Method::Get, "/api/wifi")) {
    return wifiEndpoints_.get();
  }
  if (request.matches(Api::Method::Put, "/api/wifi")) {
    return authorized(request) ? wifiEndpoints_.update(request) : unauthorized();
  }
  if (request.matches(Api::Method::Get, "/api/wifi/scan")) {
    return authorized(request) ? wifiEndpoints_.scan() : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/wifi/connect")) {
    return authorized(request) ? wifiEndpoints_.connect(request) : unauthorized();
  }
  if (request.matches(Api::Method::Get, "/api/wifi/connect")) {
    return authorized(request) ? wifiEndpoints_.connectionStatus() : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/wifi/reconnect")) {
    return authorized(request) ? wifiEndpoints_.reconnect() : unauthorized();
  }

  // /api/system and /api/system/*
  if (request.matches(Api::Method::Put, "/api/system")) {
    return authorized(request) ? systemEndpoints_.update(request) : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/system/reset")) {
    return authorized(request) ? systemEndpoints_.reset(StorageResetScope::All) : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/system/reset/settings")) {
    return authorized(request) ? systemEndpoints_.reset(StorageResetScope::Settings) : unauthorized();
  }
  if (request.matches(Api::Method::Post, "/api/system/reset/data")) {
    return authorized(request) ? systemEndpoints_.reset(StorageResetScope::Data) : unauthorized();
  }

  return Api::problem(404, "not_found", "not found");
}

bool ApiRouter::authorized(const Api::Request &request) const {
  return authorized(request.token);
}

bool ApiRouter::authorized(const String &token) const {
  return token.length() > 0 && authService_->tokenValid(token);
}

Api::Response ApiRouter::unauthorized() const {
  return Api::error(
      401, "{\"code\":\"unauthorized\",\"authenticated\":false}", "unauthorized");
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
