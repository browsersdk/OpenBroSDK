#include "brostu.h"

using namespace brostu;

namespace {

std::string JsonToString(const rapidjson::Value &value) {
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  value.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

std::string GetJsonString(const rapidjson::Value &object, const char *name) {
  if (!object.IsObject()) return {};
  const auto it = object.FindMember(name);
  if (it == object.MemberEnd() || !it->value.IsString()) return {};
  return std::string(it->value.GetString(), it->value.GetStringLength());
}

bool GetJsonBool(const rapidjson::Value &object, const char *name,
                 bool fallback) {
  if (!object.IsObject()) return fallback;
  const auto it = object.FindMember(name);
  return it != object.MemberEnd() && it->value.IsBool() ? it->value.GetBool()
                                                        : fallback;
}

int GetJsonInt(const rapidjson::Value &object, const char *name,
               int fallback) {
  if (!object.IsObject()) return fallback;
  const auto it = object.FindMember(name);
  return it != object.MemberEnd() && it->value.IsInt() ? it->value.GetInt()
                                                       : fallback;
}

int GetJsonAutoUpdateKernel(const rapidjson::Value &object, int fallback) {
  if (!object.IsObject()) return fallback;
  const auto it = object.FindMember("autoUpdateKernel");
  if (it == object.MemberEnd()) return fallback;
  if (it->value.IsBool()) return it->value.GetBool() ? 1 : 0;
  if (it->value.IsInt()) {
    const int value = it->value.GetInt();
    if (value >= -1 && value <= 1) return value;
  }
  return fallback;
}

void AddStringMember(rapidjson::Value &object, const char *name,
                     const std::string &value,
                     rapidjson::Document::AllocatorType &allocator) {
  object.AddMember(
      rapidjson::Value(name, allocator),
      rapidjson::Value(value.c_str(),
                       static_cast<rapidjson::SizeType>(value.size()),
                       allocator),
      allocator);
}

} // namespace

BroSDK::IRequest::IRequest(const RequestType &type, const std::string &json)
    : type_(type) {
  if (input_.Parse(json.data(), json.size()).HasParseError()) {
    input_.SetObject();
  }
  output_.SetObject();
}

BroSDK::IRequest::~IRequest() = default;

BroSDK::RequestType BroSDK::IRequest::GetType() const {
  return type_;
}

BroSDK::SDKInitRequest::SDKInitRequest(const std::string &json)
    : IRequest(RequestType::Init, json) {
  if (input_.IsObject()) {
    sdkApiUrl = GetJsonString(input_, "sdkApiUrl");
    workDir =
        Config::StringToPath(StringFromUtf8(GetJsonString(input_, "workDir")));
    extsDir =
        Config::StringToPath(StringFromUtf8(GetJsonString(input_, "extsDir")));
    logoPath =
        Config::StringToPath(StringFromUtf8(GetJsonString(input_, "logoPath")));
    apiKey = GetJsonString(input_, "apiKey");
    userSig = GetJsonString(input_, "userSig");
    autoUpdateKernel =
        GetJsonAutoUpdateKernel(input_, autoUpdateKernel);
    const int parsedPort = GetJsonInt(input_, "port", port);
    if (parsedPort >= 0 && parsedPort <= 65535) {
      port = static_cast<uint16_t>(parsedPort);
    }
    debug = GetJsonBool(input_, "debug", debug);
    verbose = GetJsonBool(input_, "verbose", verbose);
  }

  output_.SetObject();
  auto &allocator = output_.GetAllocator();
  AddStringMember(output_, "sdkApiUrl", sdkApiUrl, allocator);
  AddStringMember(output_, "workDir", ToUtf8String(Config::PathToString(workDir)),
                  allocator);
  if (!extsDir.empty()) {
    AddStringMember(output_, "extsDir",
                    ToUtf8String(Config::PathToString(extsDir)), allocator);
  }
  if (!logoPath.empty()) {
    AddStringMember(output_, "logoPath",
                    ToUtf8String(Config::PathToString(logoPath)), allocator);
  }
  AddStringMember(output_, "apiKey", apiKey, allocator);
  if (!userSig.empty()) {
    AddStringMember(output_, "userSig", userSig, allocator);
  }
  if (autoUpdateKernel != -1) {
    output_.AddMember("autoUpdateKernel", autoUpdateKernel != 0, allocator);
  }
  output_.AddMember("port", port, allocator);
  output_.AddMember("debug", debug, allocator);
  output_.AddMember("verbose", verbose, allocator);
}

void BroSDK::SDKInitRequest::operator=(const SDKInitRequest &other) {
  sdkApiUrl = other.sdkApiUrl;
  workDir = other.workDir;
  extsDir = other.extsDir;
  logoPath = other.logoPath;
  apiKey = other.apiKey;
  userSig = other.userSig;
  autoUpdateKernel = other.autoUpdateKernel;
  port = other.port;
  debug = other.debug;
  verbose = other.verbose;
}

std::string BroSDK::SDKInitRequest::Serialize() const {
  rapidjson::Document doc(rapidjson::kObjectType);
  auto &allocator = doc.GetAllocator();
  AddStringMember(doc, "sdkApiUrl", sdkApiUrl, allocator);
  AddStringMember(doc, "workDir", ToUtf8String(Config::PathToString(workDir)),
                  allocator);
  if (!extsDir.empty()) {
    AddStringMember(doc, "extsDir", ToUtf8String(Config::PathToString(extsDir)),
                    allocator);
  }
  if (!logoPath.empty()) {
    AddStringMember(doc, "logoPath",
                    ToUtf8String(Config::PathToString(logoPath)), allocator);
  }
  AddStringMember(doc, "apiKey", apiKey, allocator);
  if (!userSig.empty()) {
    AddStringMember(doc, "userSig", userSig, allocator);
  }
  if (autoUpdateKernel != -1) {
    doc.AddMember("autoUpdateKernel", autoUpdateKernel != 0, allocator);
  }
  doc.AddMember("port", port, allocator);
  doc.AddMember("debug", debug, allocator);
  doc.AddMember("verbose", verbose, allocator);
  return JsonToString(doc);
}
