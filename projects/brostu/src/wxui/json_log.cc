#include "brostu.h"
#include "brosdk_err_map.hpp"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <regex>
#include <sstream>
#include <utility>

#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/menu.h>

namespace brostu {
namespace {

const char *LocalizedCopy(const char *zhCN, const char *zhTW,
                          const char *enUS) {
  switch (Localization::CurrentLanguage()) {
    case Localization::Language::ZhCN:
      return zhCN;
    case Localization::Language::ZhTW:
      return zhTW;
    case Localization::Language::EnUS:
      return enUS;
  }
  return zhCN;
}

bool CopyTextToClipboard(const std::string &text) {
  if (!wxTheClipboard || !wxTheClipboard->Open()) {
    return false;
  }
  const bool copied =
      wxTheClipboard->SetData(new wxTextDataObject(wxui::Utf8ToWxString(text)));
  if (copied) {
    wxTheClipboard->Flush();
  }
  wxTheClipboard->Close();
  return copied;
}

std::string TrimUtf8(std::string value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return {};
  }
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

std::string TruncateDisplayText(const std::string &text,
                                std::size_t maxChars) {
  wxString wxText = wxui::Utf8ToWxString(text);
  if (wxText.length() <= maxChars) {
    return text;
  }
  wxText = wxText.Left(maxChars) + "...";
  return wxui::WxStringToUtf8(wxText);
}

std::string CompactLogText(std::string text) {
  for (char &ch : text) {
    if (ch == '\r' || ch == '\n' || ch == '\t') {
      ch = ' ';
    }
  }
  std::string compact;
  compact.reserve(text.size());
  bool previousSpace = false;
  for (unsigned char ch : text) {
    const bool isSpace = ch == ' ';
    if (isSpace && previousSpace) continue;
    compact.push_back(static_cast<char>(ch));
    previousSpace = isSpace;
  }
  return TruncateDisplayText(TrimUtf8(compact), 180);
}

wxString LowercaseUtf8(const std::string &text) {
  wxString value = wxui::Utf8ToWxString(text);
  value.MakeLower();
  return value;
}

bool ContainsKeyword(const std::string &text, const wxString &lowerKeyword) {
  if (lowerKeyword.IsEmpty()) return true;
  return LowercaseUtf8(text).Find(lowerKeyword) != wxNOT_FOUND;
}

bool LogEntryMatchesKeyword(const JsonLogEntry &entry,
                            const wxString &lowerKeyword) {
  if (lowerKeyword.IsEmpty()) return true;
  return ContainsKeyword(entry.time, lowerKeyword) ||
         ContainsKeyword(entry.code, lowerKeyword) ||
         ContainsKeyword(entry.codeName, lowerKeyword) ||
         ContainsKeyword(entry.eventId, lowerKeyword) ||
         ContainsKeyword(entry.eventName, lowerKeyword) ||
         ContainsKeyword(entry.reportLog, lowerKeyword) ||
         ContainsKeyword(entry.summary, lowerKeyword) ||
         ContainsKeyword(entry.messageDetail, lowerKeyword) ||
         ContainsKeyword(entry.detail, lowerKeyword) ||
         ContainsKeyword(entry.rawJson, lowerKeyword);
}

std::string LogStatusText(std::size_t visible, std::size_t total,
                          bool filtering) {
  std::ostringstream out;
  if (filtering) {
    out << LocalizedCopy("过滤结果 ", "篩選結果 ", "Filtered ")
        << visible << " / " << total
        << LocalizedCopy(" 条日志。", " 筆日誌。", " logs.");
  } else {
    out << LocalizedCopy("共 ", "共 ", "Total ")
        << total
        << LocalizedCopy(" 条日志。", " 筆日誌。", " logs.");
  }
  return out.str();
}

std::string LogEntrySummary(const std::string &text) {
  std::string summary = TrimUtf8(text);
  if (summary.rfind("==", 0) == 0) {
    const std::size_t end = summary.find("==", 2);
    if (end != std::string::npos) {
      summary = TrimUtf8(summary.substr(end + 2));
    }
  }
  if (summary.empty()) summary = text;
  return CompactLogText(summary);
}

std::string DataForEntry(const JsonLogEntry &entry) {
  if (!entry.rawJson.empty()) return entry.rawJson;
  if (!entry.detail.empty()) return entry.detail;
  return entry.summary;
}

const rapidjson::Value *FindMember(const rapidjson::Value &object,
                                   const char *name);
std::string JsonToString(const rapidjson::Value &value, bool pretty);
std::string JsonValueToDisplayString(const rapidjson::Value &value);
std::string ReadDisplayField(const rapidjson::Value &object, const char *name);
bool TryParseCodeText(const std::string &text, std::int64_t *out);
bool IsSdkServerLogV2(const rapidjson::Value &object);
bool IsDurableReplayLog(const rapidjson::Value &object);
std::string ExtractLogDisplayTime(const std::string &fallbackTime,
                                  const std::string &rawJson);
std::string ReadNestedDisplayField(const rapidjson::Value &object,
                                   const char *objectName,
                                   const char *fieldName);
const rapidjson::Value *FindNestedMember(const rapidjson::Value &object,
                                         const char *objectName,
                                         const char *fieldName);

std::string ExtractLogCode(const std::string &text, const std::string &rawJson) {
  auto normalize = [](const std::string &codeText) -> std::string {
    std::int64_t code = 0;
    if (!TryParseCodeText(codeText, &code)) return codeText;
    const std::int64_t normalized = brosdk_err_map::NormalizeCode(code);
    return std::to_string(normalized);
  };

  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(rawJson);
  if (!trimmed.empty() &&
      !doc.Parse(trimmed.data(), trimmed.size()).HasParseError() &&
      doc.IsObject()) {
    if (IsSdkServerLogV2(doc)) {
      if (const auto *code = FindNestedMember(doc, "code", "value")) {
        return normalize(JsonValueToDisplayString(*code));
      }
    }
    if (const auto *code = FindMember(doc, "code")) {
      return normalize(JsonValueToDisplayString(*code));
    }
  }

  std::smatch match;
  static const std::regex kCodeLineRegex(R"((?:^|\n)\s*code\s*:\s*([^\s\r\n]+))",
                                         std::regex::icase);
  if (std::regex_search(text, match, kCodeLineRegex) && match.size() > 1) {
    return normalize(match[1].str());
  }
  return "-";
}

std::string ExtractLogEventId(const std::string &text,
                              const std::string &rawJson) {
  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(rawJson);
  if (!trimmed.empty() &&
      !doc.Parse(trimmed.data(), trimmed.size()).HasParseError() &&
      doc.IsObject()) {
    if (IsSdkServerLogV2(doc)) {
      if (const auto *eventId = FindNestedMember(doc, "event", "id")) {
        return JsonValueToDisplayString(*eventId);
      }
    }
    if (const auto *eventId = FindMember(doc, "eventId")) {
      return JsonValueToDisplayString(*eventId);
    }
  }

  std::smatch match;
  static const std::regex kEventIdLineRegex(
      R"((?:^|\n)\s*event\s*:\s*([^\s\r\n]+))", std::regex::icase);
  if (std::regex_search(text, match, kEventIdLineRegex) && match.size() > 1) {
    return match[1].str();
  }
  return "-";
}

std::string ExtractLogEventName(const std::string &eventIdText) {
  std::int64_t eventId = 0;
  if (!TryParseCodeText(eventIdText, &eventId)) return "-";
  const auto normalized = brosdk_err_map::NormalizeCode(eventId);
  std::string name =
      TrimUtf8(BroSDK::EventName(static_cast<int32_t>(normalized)).Utf8());
  if (!name.empty() && name != "Unknown err code.") {
    return name;
  }
  if (const auto *mapped = brosdk_err_map::Find(normalized)) {
    return mapped->message;
  }
  return "-";
}

bool TryParseCodeText(const std::string &text, std::int64_t *out) {
  if (!out) return false;
  const std::string trimmed = TrimUtf8(text);
  if (trimmed.empty() || trimmed == "-") return false;
  try {
    std::size_t pos = 0;
    const long long value = std::stoll(trimmed, &pos, 0);
    if (pos != trimmed.size()) return false;
    *out = static_cast<std::int64_t>(value);
    return true;
  } catch (...) {
    return false;
  }
}

std::string ExtractLogCodeName(const std::string &codeText) {
  std::int64_t code = 0;
  if (!TryParseCodeText(codeText, &code)) return "-";
  const auto normalized = brosdk_err_map::NormalizeCode(code);
  String sdkName = BroSDK::ErrorName(static_cast<int32_t>(normalized));
  std::string name = TrimUtf8(sdkName.Utf8());
  if (!name.empty()) {
    return name;
  }
  if (const auto *mapped = brosdk_err_map::Find(normalized)) {
    return mapped->key;
  }
  return "-";
}

bool IsBroReportLogJson(const std::string &rawJson) {
  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(rawJson);
  if (trimmed.empty() ||
      doc.Parse(trimmed.data(), trimmed.size()).HasParseError() ||
      !doc.IsObject()) {
    return false;
  }

  if (IsSdkServerLogV2(doc)) return true;

  for (const char *required :
       {"timestamp", "categoryId", "eventId", "level", "code", "envId",
        "deviceId", "message"}) {
    if (!FindMember(doc, required)) return false;
  }
  return true;
}

std::string BoolColumnText(bool value) {
  return value ? "Y" : "N";
}

bool IsReportLogEntry(const JsonLogEntry &entry) {
  return entry.reportLog == "Y";
}

std::string PrefixDurableReplay(std::string text, bool replayed) {
  if (!replayed) return text;
  return std::string(LocalizedCopy("[历史重试] ", "[歷史重試] ",
                                   "[Historical retry] ")) +
         text;
}

std::string ExtractLogMessageSummary(const std::string &text,
                                     const std::string &rawJson) {
  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(rawJson);
  bool replayed = false;
  if (!trimmed.empty() &&
      !doc.Parse(trimmed.data(), trimmed.size()).HasParseError() &&
      doc.IsObject()) {
    replayed = IsDurableReplayLog(doc);
    if (IsSdkServerLogV2(doc)) {
      std::string summary = ReadNestedDisplayField(doc, "operation", "summary");
      if (summary.empty()) {
        summary = ReadNestedDisplayField(doc, "event", "name");
      }
      if (!summary.empty()) {
        return CompactLogText(PrefixDurableReplay(summary, replayed));
      }
    }
    if (const auto *message = FindMember(doc, "message")) {
      const std::string display = TrimUtf8(JsonValueToDisplayString(*message));
      if (!display.empty()) {
        return CompactLogText(PrefixDurableReplay(display, replayed));
      }
    }
  }

  std::smatch match;
  static const std::regex kMessageLineRegex(
      R"((?:^|\n)\s*message\s*:\s*([^\r\n]+))", std::regex::icase);
  if (std::regex_search(text, match, kMessageLineRegex) && match.size() > 1) {
    return CompactLogText(match[1].str());
  }
  return PrefixDurableReplay(LogEntrySummary(text), replayed);
}

std::string ExtractLogMessageDetail(const std::string &text,
                                    const std::string &rawJson) {
  const std::string trimmed = TrimUtf8(rawJson);
  if (!trimmed.empty()) {
    return CompactLogText(trimmed);
  }

  return CompactLogText(text);
}

const char *ColorForLogLevel(JsonLogLevel level) {
  switch (level) {
    case JsonLogLevel::Success:
      return "#FF22C55E";
    case JsonLogLevel::Warn:
      return "#FFFACC15";
    case JsonLogLevel::Error:
      return "#FFFF6B6B";
    case JsonLogLevel::Info:
    default:
      return "#FFFFFFFF";
  }
}

wxui::DialogSpec MakeJsonDetailDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "jsonDetail";
  spec.title =
      LocalizedCopy("日志详情", "日誌詳情", "Log Details");
  spec.xml = "json_detail.xml";
  spec.size = wxSize(900, 620);
  spec.center = false;
  return spec;
}

wxui::DialogSpec MakeBroLogDetailDialogSpec() {
  wxui::DialogSpec spec;
  spec.name = "broLogDetail";
  spec.title = LocalizedCopy("SDK 上报日志", "SDK 上報日誌", "SDK Report Log");
  spec.xml = "brolog_detail.xml";
  spec.size = wxSize(940, 700);
  spec.center = false;
  return spec;
}

std::string JsonToString(const rapidjson::Value &value, bool pretty) {
  rapidjson::StringBuffer buffer;
  if (pretty) {
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
  } else {
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    value.Accept(writer);
  }
  return std::string(buffer.GetString(), buffer.GetSize());
}

const rapidjson::Value *FindMember(const rapidjson::Value &object,
                                   const char *name) {
  if (!object.IsObject() || !name) return nullptr;
  const auto it = object.FindMember(name);
  return it == object.MemberEnd() ? nullptr : &it->value;
}

std::string JsonValueToDisplayString(const rapidjson::Value &value) {
  if (value.IsString()) {
    return {value.GetString(), value.GetStringLength()};
  }
  if (value.IsInt64()) return std::to_string(value.GetInt64());
  if (value.IsUint64()) return std::to_string(value.GetUint64());
  if (value.IsInt()) return std::to_string(value.GetInt());
  if (value.IsUint()) return std::to_string(value.GetUint());
  if (value.IsBool()) return value.GetBool() ? "true" : "false";
  if (value.IsNull()) return "null";
  if (value.IsObject() || value.IsArray()) return JsonToString(value, false);
  return {};
}

std::string ReadDisplayField(const rapidjson::Value &object,
                             const char *name) {
  const rapidjson::Value *value = FindMember(object, name);
  return value ? JsonValueToDisplayString(*value) : std::string{};
}

bool IsSdkServerLogV2(const rapidjson::Value &object) {
  const rapidjson::Value *schema = FindMember(object, "schemaVersion");
  return schema && schema->IsString() &&
         std::string(schema->GetString(), schema->GetStringLength()) ==
             "sdk-server-log-v2";
}

bool IsDurableReplayLog(const rapidjson::Value &object) {
  const rapidjson::Value *delivery = FindMember(object, "delivery");
  if (!delivery || !delivery->IsObject()) return false;
  const rapidjson::Value *replayed = FindMember(*delivery, "replayed");
  return replayed && replayed->IsBool() && replayed->GetBool();
}

std::string ReadNestedDisplayField(const rapidjson::Value &object,
                                   const char *objectName,
                                   const char *fieldName) {
  const rapidjson::Value *nested = FindMember(object, objectName);
  if (!nested || !nested->IsObject()) return {};
  return ReadDisplayField(*nested, fieldName);
}

const rapidjson::Value *FindNestedMember(const rapidjson::Value &object,
                                         const char *objectName,
                                         const char *fieldName) {
  const rapidjson::Value *nested = FindMember(object, objectName);
  if (!nested || !nested->IsObject()) return nullptr;
  return FindMember(*nested, fieldName);
}

std::string BroLogLevelName(const std::string &levelText) {
  const int level = stl::Utils::StringToInteger<int>(levelText, -1);
  switch (level) {
    case 0:
      return "DEBUG";
    case 1:
      return "INFO";
    case 2:
      return "WARN";
    case 3:
      return "ERROR";
    case 4:
      return "FATAL";
    case 5:
      return "PANIC";
    default:
      return "UNKNOWN";
  }
}

std::string FormatTimestampMs(const std::string &timestampText) {
  const std::int64_t timestamp =
      stl::Utils::StringToInteger<std::int64_t>(timestampText, 0);
  if (timestamp <= 0) return {};

  const std::time_t seconds = static_cast<std::time_t>(timestamp / 1000);
  const int millis = static_cast<int>(timestamp % 1000);
  wxDateTime dt(seconds);
  std::ostringstream out;
  out << wxui::WxStringToUtf8(dt.FormatISOCombined(' ')) << '.'
      << std::setw(3) << std::setfill('0') << millis;
  return out.str();
}

std::string ExtractLogDisplayTime(const std::string &fallbackTime,
                                  const std::string &rawJson) {
  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(rawJson);
  if (trimmed.empty() ||
      doc.Parse(trimmed.data(), trimmed.size()).HasParseError() ||
      !doc.IsObject() || !IsSdkServerLogV2(doc) ||
      !IsDurableReplayLog(doc)) {
    return fallbackTime;
  }

  const std::string formatted =
      FormatTimestampMs(ReadDisplayField(doc, "timestampMs"));
  const std::size_t separator = formatted.find(' ');
  if (separator != std::string::npos && formatted.size() >= separator + 9)
    return formatted.substr(separator + 1, 8);
  return formatted.empty() ? fallbackTime : formatted;
}

struct BroLogDetail final {
  std::string rawJson;
  std::string prettyRawJson;
  std::string timestamp;
  std::string timestampLocal;
  std::string categoryId;
  std::string eventId;
  std::string level;
  std::string levelName;
  std::string code;
  std::string envId;
  std::string deviceId;
  std::string message;
  std::string extraRaw;
  std::string extraPretty;
  std::string categoryName;
  std::string eventName;
  std::string codeName;
  std::string statusName;
};

std::string NormalizeCodeText(const std::string &text) {
  std::int64_t code = 0;
  if (!TryParseCodeText(text, &code)) return text;
  return std::to_string(brosdk_err_map::NormalizeCode(code));
}

std::string BroLogCategoryName(const std::string &text) {
  std::int64_t categoryId = 0;
  if (!TryParseCodeText(text, &categoryId)) return {};
  switch (categoryId) {
    case 10000:
      return "SDK";
    case 20000:
      return "Browser";
    case 0:
      return "Unknown";
    default:
      return {};
  }
}

void ApplyBrosdkErrMapping(BroLogDetail *detail) {
  if (!detail) return;

  if (detail->categoryName.empty()) {
    detail->categoryName = BroLogCategoryName(detail->categoryId);
  }

  std::int64_t eventId = 0;
  if (detail->eventName.empty() &&
      TryParseCodeText(detail->eventId, &eventId)) {
    if (const auto *mapped = brosdk_err_map::Find(eventId)) {
      detail->eventName = mapped->message;
    }
  }

  std::int64_t code = 0;
  if (TryParseCodeText(detail->code, &code)) {
    const std::int64_t normalized = brosdk_err_map::NormalizeCode(code);
    detail->code = std::to_string(normalized);
    if (const auto *mapped = brosdk_err_map::Find(normalized)) {
      if (detail->codeName.empty()) {
        detail->codeName = mapped->key;
      }
      if (detail->statusName.empty()) {
        detail->statusName = mapped->message;
      }
    }
  }
}

bool TryParseBroLogDetail(const std::string &json, BroLogDetail *out) {
  if (!out) return false;

  rapidjson::Document doc;
  const std::string trimmed = TrimUtf8(json);
  if (trimmed.empty() ||
      doc.Parse(trimmed.data(), trimmed.size()).HasParseError() ||
      !doc.IsObject()) {
    return false;
  }

  if (IsSdkServerLogV2(doc)) {
    BroLogDetail detail;
    detail.rawJson = trimmed;
    detail.prettyRawJson = JsonToString(doc, true);
    detail.timestamp = ReadDisplayField(doc, "timestampMs");
    detail.timestampLocal = FormatTimestampMs(detail.timestamp);
    detail.categoryId = ReadDisplayField(doc, "category");
    detail.categoryName = detail.categoryId;
    detail.eventId = ReadNestedDisplayField(doc, "event", "id");
    detail.eventName = ReadNestedDisplayField(doc, "event", "name");
    detail.level = ReadDisplayField(doc, "level");
    detail.levelName = detail.level;
    detail.code = NormalizeCodeText(ReadNestedDisplayField(doc, "code", "value"));
    detail.codeName = ReadNestedDisplayField(doc, "code", "name");
    detail.statusName = ReadNestedDisplayField(doc, "code", "message");
    if (const rapidjson::Value *env = FindMember(doc, "env");
        env && env->IsObject()) {
      detail.envId = ReadDisplayField(*env, "id");
    }
    if (const rapidjson::Value *context = FindMember(doc, "context");
        context && context->IsObject()) {
      if (const rapidjson::Value *device = FindMember(*context, "device");
          device && device->IsObject()) {
        detail.deviceId = ReadDisplayField(*device, "deviceId");
      }
    }
    detail.message = ReadNestedDisplayField(doc, "operation", "summary");
    if (detail.message.empty()) detail.message = detail.eventName;
    if (const rapidjson::Value *uploadExtra = FindMember(doc, "uploadExtra")) {
      detail.extraRaw = JsonValueToDisplayString(*uploadExtra);
      if (uploadExtra->IsObject() || uploadExtra->IsArray()) {
        detail.extraPretty = JsonToString(*uploadExtra, true);
      }
    } else if (const rapidjson::Value *debug = FindMember(doc, "debug")) {
      detail.extraRaw = JsonValueToDisplayString(*debug);
      if (debug->IsObject() || debug->IsArray()) {
        detail.extraPretty = JsonToString(*debug, true);
      }
    }
    *out = std::move(detail);
    return true;
  }

  for (const char *required :
       {"timestamp", "categoryId", "eventId", "level", "code", "envId",
        "deviceId", "message"}) {
    if (!FindMember(doc, required)) return false;
  }

  BroLogDetail detail;
  detail.rawJson = trimmed;
  detail.prettyRawJson = JsonToString(doc, true);
  detail.timestamp = ReadDisplayField(doc, "timestamp");
  detail.timestampLocal = FormatTimestampMs(detail.timestamp);
  detail.categoryId = ReadDisplayField(doc, "categoryId");
  detail.eventId = ReadDisplayField(doc, "eventId");
  detail.level = ReadDisplayField(doc, "level");
  detail.levelName = BroLogLevelName(detail.level);
  detail.code = NormalizeCodeText(ReadDisplayField(doc, "code"));
  detail.envId = ReadDisplayField(doc, "envId");
  detail.deviceId = ReadDisplayField(doc, "deviceId");
  detail.message = ReadDisplayField(doc, "message");

  if (const rapidjson::Value *extra = FindMember(doc, "extra")) {
    if (extra->IsString()) {
      detail.extraRaw = {extra->GetString(), extra->GetStringLength()};
    } else if (extra->IsObject() || extra->IsArray()) {
      detail.extraRaw = JsonToString(*extra, false);
    } else {
      detail.extraRaw = JsonValueToDisplayString(*extra);
    }
  }

  if (!detail.extraRaw.empty()) {
    rapidjson::Document extraDoc;
    if (!extraDoc.Parse(detail.extraRaw.data(), detail.extraRaw.size())
             .HasParseError()) {
      detail.extraPretty = JsonToString(extraDoc, true);
      if (extraDoc.IsObject()) {
        detail.categoryName = ReadDisplayField(extraDoc, "categoryName");
        detail.eventName = ReadDisplayField(extraDoc, "eventName");
        detail.codeName = ReadDisplayField(extraDoc, "codeName");
        detail.statusName = ReadDisplayField(extraDoc, "statusName");
      }
    }
  }

  ApplyBrosdkErrMapping(&detail);

  *out = std::move(detail);
  return true;
}

class JsonDetailDialog final : public wxui::Dialog {
public:
  JsonDetailDialog(wxWindow *parent, JsonLogEntry entry)
      : wxui::Dialog(parent, MakeJsonDetailDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        entry_(std::move(entry)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary, "json_detail.xml",
                             &contentError)) {
      wxLogError("JsonDetailDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    SetText("jsonDetailTitle",
            LocalizedCopy("日志详情", "日誌詳情", "Log Details"));
    SetText("jsonWrapLines",
            LocalizedCopy("多行显示", "多行顯示", "Wrap lines"));
    SetText("btnJsonRaw", LocalizedCopy("原始", "原始", "Raw"));
    SetText("btnJsonFormat", LocalizedCopy("格式化 JSON", "格式化 JSON",
                                           "Format JSON"));
    SetText("btnJsonMinify", LocalizedCopy("压缩 JSON", "壓縮 JSON",
                                           "Minify JSON"));
    SetText("btnJsonCopy", LocalizedCopy("复制数据", "複製資料", "Copy Data"));
    SetText("btnJsonClose", LocalizedCopy("关闭", "關閉", "Close"));

    viewer_ =
        dynamic_cast<wxui::JsonViewer *>(mgr_->FindControl("jsonDetailViewer"));
    wrapLines_ =
        dynamic_cast<wxui::Option *>(mgr_->FindControl("jsonWrapLines"));
    if (wrapLines_) {
      wrapLines_->SetSelected(true);
      wrapLines_->Bind("click", [this](const wxui::NotifyEvent &) {
        if (viewer_) viewer_->SetWrapLines(wrapLines_->IsSelected());
      });
    }
    if (viewer_) {
      viewer_->SetMode(wxui::JsonViewMode::Raw);
      viewer_->SetJson(DataForEntry(entry_));
      viewer_->SetWrapLines(true);
    }

    BindButton("btnJsonRaw", [this] {
      if (viewer_) viewer_->SetMode(wxui::JsonViewMode::Raw);
      SetStatus(LocalizedCopy("显示接口返回的原始数据。",
                              "顯示介面返回的原始資料。",
                              "Showing raw returned data."));
    });
    BindButton("btnJsonFormat", [this] {
      if (viewer_) viewer_->SetMode(wxui::JsonViewMode::Pretty);
      SetStatus(LocalizedCopy("JSON 已格式化显示。", "JSON 已格式化顯示。",
                              "JSON formatted."));
    });
    BindButton("btnJsonMinify", [this] {
      if (viewer_) viewer_->SetMode(wxui::JsonViewMode::Minified);
      SetStatus(LocalizedCopy("JSON 已压缩显示。", "JSON 已壓縮顯示。",
                              "JSON minified."));
    });
    BindButton("btnJsonCopy", [this] {
      const std::string text =
          viewer_ ? viewer_->GetDisplayedText() : DataForEntry(entry_);
      SetStatus(CopyTextToClipboard(text)
                    ? LocalizedCopy("数据已复制。", "資料已複製。",
                                    "Data copied.")
                    : LocalizedCopy("复制失败，剪贴板不可用。",
                                    "複製失敗，剪貼簿不可用。",
                                    "Copy failed: clipboard is unavailable."));
    });
    BindButton("btnJsonClose", [this] { EndModal(wxID_OK); });

    const std::string header =
        entry_.codeName.empty() || entry_.codeName == "-"
            ? entry_.summary
            : entry_.codeName + " / " + entry_.eventName + " / evtId " +
                  entry_.eventId;
    SetStatus(header);

    SetClientSize(mgr_->GetPreferredSize(wxSize(900, 620)));
    SetMinSize(wxSize(620, 420));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_) return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetStatus(const std::string &text) {
    SetText("jsonDetailStatus", text);
  }

  template <class Fn>
  void BindButton(const std::string &name, Fn fn) {
    if (!mgr_) return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click", [fn = std::move(fn)](const wxui::NotifyEvent &) {
        fn();
      });
    }
  }

  JsonLogEntry entry_;
  wxui::UIManager *mgr_ = nullptr;
  wxui::JsonViewer *viewer_ = nullptr;
  wxui::Option *wrapLines_ = nullptr;
};

class BroLogDetailDialog final : public wxui::Dialog {
public:
  BroLogDetailDialog(wxWindow *parent, BroLogDetail detail)
      : wxui::Dialog(parent, MakeBroLogDetailDialogSpec(), wxID_ANY,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        detail_(std::move(detail)) {
    ResourceBundle::ApplyAppIcon(this);
    FontManager::ApplyToWindow(this);
    BuildLayout();
    CentreOnParent();
  }

private:
  void BuildLayout() {
    mgr_ = EnsureUiManager();

    std::string contentError;
    if (!wxui::LoadUiContent(mgr_, ResourceBundle::ResourceRoot(),
                             ResourceBundle::LoadBinary, "brolog_detail.xml",
                             &contentError)) {
      wxLogError("BroLogDetailDialog: %s", contentError.c_str());
    }
    FontManager::ApplyToWindow(mgr_);

    SetTitle(wxui::Utf8ToWxString(
        LocalizedCopy("SDK 上报日志", "SDK 上報日誌", "SDK Report Log")));
    SetText("broLogTitle",
            LocalizedCopy("SDK 上报日志", "SDK 上報日誌", "SDK Report Log"));
    SetText("broLogHint",
            LocalizedCopy("按 SDK 上报回显结构只读展示。",
                          "按 SDK 上報回顯結構唯讀顯示。",
                          "Read-only view of the SDK report-log echo."));
    SetText("broLogMessageLabel", "message:");
    SetText("broLogExtraLabel", "extra:");
    SetText("broLogRawLabel", "raw JSON:");
    SetText("btnBroLogCopyRaw",
            LocalizedCopy("复制原始 JSON", "複製原始 JSON", "Copy Raw JSON"));
    SetText("btnBroLogCopyExtra",
            LocalizedCopy("复制 extra", "複製 extra", "Copy Extra"));
    SetText("btnBroLogClose", LocalizedCopy("关闭", "關閉", "Close"));

    SetEditValue("broLogEnvId", detail_.envId);
    SetEditValue("broLogDeviceId", detail_.deviceId);
    SetEditValue("broLogLevel", detail_.level + " / " + detail_.levelName);
    SetEditValue("broLogCode", detail_.code);
    SetEditValue("broLogCategoryId", detail_.categoryId);
    SetEditValue("broLogEventId", detail_.eventId);
    SetEditValue("broLogTimestamp", detail_.timestamp);
    SetEditValue("broLogTimeLocal",
                 detail_.timestampLocal.empty() ? "-" : detail_.timestampLocal);
    SetEditValue("broLogCategoryName",
                 detail_.categoryName.empty() ? "-" : detail_.categoryName);
    SetEditValue("broLogEventName",
                 detail_.eventName.empty() ? "-" : detail_.eventName);
    SetEditValue("broLogCodeName",
                 detail_.codeName.empty() ? "-" : detail_.codeName);
    SetEditValue("broLogStatusName",
                 detail_.statusName.empty() ? "-" : detail_.statusName);
    SetRichEditValue("broLogMessage", detail_.message);
    SetRichEditValue("broLogExtra",
                     detail_.extraPretty.empty() ? detail_.extraRaw
                                                 : detail_.extraPretty);
    SetRichEditValue("broLogRaw", detail_.prettyRawJson);

    for (const char *name :
         {"broLogEnvId", "broLogDeviceId", "broLogLevel", "broLogCode",
          "broLogCategoryId", "broLogEventId", "broLogTimestamp",
          "broLogTimeLocal", "broLogCategoryName", "broLogEventName",
          "broLogCodeName", "broLogStatusName", "broLogMessage",
          "broLogExtra", "broLogRaw"}) {
      SetReadOnly(name);
    }

    SetStatus(LocalizedCopy("双击日志项打开；内容只读，可复制原始 JSON 或 extra。",
                            "雙擊日誌項開啟；內容唯讀，可複製原始 JSON 或 extra。",
                            "Read-only report log. Raw JSON and extra can be copied."));
    BindButton("btnBroLogCopyRaw", [this] {
      SetStatus(CopyTextToClipboard(detail_.prettyRawJson)
                    ? LocalizedCopy("原始 JSON 已复制。", "原始 JSON 已複製。",
                                    "Raw JSON copied.")
                    : LocalizedCopy("复制失败，剪贴板不可用。",
                                    "複製失敗，剪貼簿不可用。",
                                    "Copy failed: clipboard unavailable."));
    });
    BindButton("btnBroLogCopyExtra", [this] {
      const std::string extra =
          detail_.extraPretty.empty() ? detail_.extraRaw : detail_.extraPretty;
      SetStatus(CopyTextToClipboard(extra)
                    ? LocalizedCopy("extra 已复制。", "extra 已複製。",
                                    "Extra copied.")
                    : LocalizedCopy("复制失败，剪贴板不可用。",
                                    "複製失敗，剪貼簿不可用。",
                                    "Copy failed: clipboard unavailable."));
    });
    BindButton("btnBroLogClose", [this] { EndModal(wxID_OK); });

    SetClientSize(mgr_->GetPreferredSize(wxSize(940, 700)));
    SetMinSize(wxSize(720, 520));
    Layout();
    mgr_->SetSize(GetClientSize());
    mgr_->SendSizeEvent();
  }

  void SetText(const std::string &name, const std::string &text) {
    if (!mgr_) return;
    if (auto *control = mgr_->FindControl(name)) {
      control->SetText(text);
    }
  }

  void SetEditValue(const std::string &name, const std::string &text) {
    if (!mgr_) return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetValue(std::string_view(text));
    }
  }

  void SetRichEditValue(const std::string &name, const std::string &text) {
    if (!mgr_) return;
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetValue(std::string_view(text));
    }
  }

  void SetReadOnly(const std::string &name) {
    if (!mgr_) return;
    if (auto *edit = dynamic_cast<wxui::Edit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
      return;
    }
    if (auto *edit = dynamic_cast<wxui::RichEdit *>(mgr_->FindControl(name))) {
      edit->SetReadOnly(true);
    }
  }

  void SetStatus(const std::string &text) {
    SetText("broLogStatus", text);
  }

  template <class Fn>
  void BindButton(const std::string &name, Fn fn) {
    if (!mgr_) return;
    if (auto *button = mgr_->FindControl(name)) {
      button->Bind("click", [fn = std::move(fn)](const wxui::NotifyEvent &) {
        fn();
      });
    }
  }

  BroLogDetail detail_;
  wxui::UIManager *mgr_ = nullptr;
};

} // namespace

JsonLogEntry MakeJsonLogEntry(const std::string &time,
                              const std::string &text,
                              const std::string &rawJson,
                              const std::string &defaultEvent,
                              JsonLogLevel level) {
  (void)defaultEvent;
  const std::string code = ExtractLogCode(text, rawJson);
  const std::string eventId = ExtractLogEventId(text, rawJson);
  return {ExtractLogDisplayTime(time, rawJson),
          code,
          ExtractLogCodeName(code),
          eventId,
          ExtractLogEventName(eventId),
          BoolColumnText(IsBroReportLogJson(rawJson)),
          ExtractLogMessageSummary(text, rawJson),
          ExtractLogMessageDetail(text, rawJson),
          text,
          rawJson,
          level};
}

void JsonLogListController::Attach(wxWindow *owner, wxui::List *list,
                                   wxui::Control *statusLabel) {
  owner_ = owner;
  list_ = list;
  statusLabel_ = statusLabel;
  if (!list_) return;

  list_->Bind("itemselect", [this](const wxui::NotifyEvent &) {
    PauseAutoScroll();
  });
  list_->Bind("itemclick", [this](const wxui::NotifyEvent &) {
    PauseAutoScroll();
  });
  list_->Bind("itemactivate", [this](const wxui::NotifyEvent &event) {
    PauseAutoScroll();
    ShowDetails(event.param1);
  });
  list_->Bind("itemcontext", [this](const wxui::NotifyEvent &event) {
    PauseAutoScroll();
    ShowContextMenu(event.param1, event.x, event.y);
  });
  list_->Bind("killfocus", [this](const wxui::NotifyEvent &) {
    ResumeAutoScroll();
  });
  RebuildList();
}

void JsonLogListController::SetMaxRows(std::size_t maxRows) {
  maxRows_ = std::max<std::size_t>(1, maxRows);
  if (entries_.size() > maxRows_) {
    entries_.resize(maxRows_);
    RebuildList();
  }
}

void JsonLogListController::Clear() {
  entries_.clear();
  visibleEntryIndexes_.clear();
  autoScrollPaused_ = false;
  RebuildList();
}

void JsonLogListController::Append(JsonLogEntry entry) {
  const int selectedRow = list_ ? list_->GetCurSel() : -1;
  const std::size_t previousEntryIndex =
      selectedRow >= 0 &&
              selectedRow < static_cast<int>(visibleEntryIndexes_.size())
          ? visibleEntryIndexes_[static_cast<std::size_t>(selectedRow)]
          : entries_.size();
  const int previousTop =
      selectedRow >= 0 && list_ ? list_->GetItemTop(selectedRow) : 0;
  const int previousScroll = list_ ? list_->GetListScrollPos() : 0;

  entries_.insert(entries_.begin(), std::move(entry));
  if (entries_.size() > maxRows_) {
    entries_.resize(maxRows_);
  }
  RebuildList();
  if (autoScrollPaused_ && previousEntryIndex < maxRows_) {
    PreserveCurrentItem(previousEntryIndex + 1, previousTop, previousScroll);
  } else {
    FollowLatestItem();
  }
}

void JsonLogListController::SetFilterKeyword(std::string keyword) {
  filterKeyword_ = TrimUtf8(std::move(keyword));
  RebuildList();
}

void JsonLogListController::SetShowReportLogsOnly(bool reportOnly) {
  if (showReportLogsOnly_ == reportOnly) return;
  showReportLogsOnly_ = reportOnly;
  RebuildList();
}

void JsonLogListController::ApplyLocalization() {
  if (!list_) return;
  auto *header = list_->GetHeader();
  if (!header) return;

  auto setColumn = [header](std::size_t index, const char *zhCN,
                            const char *zhTW, const char *enUS) {
    if (auto *child = header->GetChild(index)) {
      child->SetText(LocalizedCopy(zhCN, zhTW, enUS));
    }
  };
  setColumn(1, "代码", "代碼", "Code");
  setColumn(2, "短标识", "短標識", "Name");
  setColumn(3, "事件ID", "事件ID", "evtId");
  setColumn(4, "事件类型", "事件類型", "evtType");
  setColumn(5, "上报", "上報", "Report");
  setColumn(6, "消息简述", "訊息簡述", "Summary");
  setColumn(7, "消息详情", "訊息詳情", "Detail");
  return;

#if 0
  struct Column {
    std::size_t index;
    const char *zhCN;
    const char *zhTW;
    const char *enUS;
  };
  for (const auto &column : {
           Column{1, "代码", "代碼", "Code"},
           Column{2, "短标识", "短標識", "Name"},
           Column{3, "事件ID", "事件ID", "evtId"},
           Column{4, "消息简述", "訊息簡述", "Summary"},
           Column{5, "消息详情", "訊息詳情", "Detail"},
       }) {
    if (auto *child = header->GetChild(column.index)) {
      child->SetText(LocalizedCopy(column.zhCN, column.zhTW, column.enUS));
    }
  }
#endif
}

const JsonLogEntry *JsonLogListController::GetEntry(int rowIndex) const {
  if (rowIndex < 0 ||
      rowIndex >= static_cast<int>(visibleEntryIndexes_.size())) {
    return nullptr;
  }
  const std::size_t entryIndex =
      visibleEntryIndexes_[static_cast<std::size_t>(rowIndex)];
  if (entryIndex >= entries_.size()) return nullptr;
  return &entries_[entryIndex];
}

void JsonLogListController::RebuildList() {
  if (!list_) return;
  list_->ClearItems();
  visibleEntryIndexes_.clear();
  const std::string trimmedFilter = TrimUtf8(filterKeyword_);
  const wxString lowerKeyword = LowercaseUtf8(trimmedFilter);
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    const auto &entry = entries_[i];
    if (showReportLogsOnly_ && !IsReportLogEntry(entry)) continue;
    if (!LogEntryMatchesKeyword(entry, lowerKeyword)) continue;
    visibleEntryIndexes_.push_back(i);
    if (auto *item = list_->AppendTextItemUtf8(
            {entry.time, entry.code, entry.codeName, entry.eventId,
             entry.eventName, entry.reportLog, entry.summary,
             entry.messageDetail},
            28)) {
      item->SetAttribute("textcolor", ColorForLogLevel(entry.level));
    }
  }
  SetStatus(LogStatusText(visibleEntryIndexes_.size(), entries_.size(),
                          showReportLogsOnly_ || !trimmedFilter.empty()));
}

void JsonLogListController::FollowLatestItem() {
  if (!list_ || visibleEntryIndexes_.empty()) return;
  list_->SelectItem(0, false);
  list_->ScrollToTop();
}

void JsonLogListController::PreserveCurrentItem(std::size_t previousEntryIndex,
                                                int previousTop,
                                                int previousScroll) {
  if (!list_) return;
  for (std::size_t row = 0; row < visibleEntryIndexes_.size(); ++row) {
    if (visibleEntryIndexes_[row] == previousEntryIndex) {
      list_->SelectItem(static_cast<int>(row), false);
      const int nextTop = list_->GetItemTop(static_cast<int>(row));
      list_->RestoreListScrollPos(nextTop - previousTop);
      return;
    }
  }
  list_->RestoreListScrollPos(previousScroll);
}

void JsonLogListController::PauseAutoScroll() {
  autoScrollPaused_ = true;
}

void JsonLogListController::ResumeAutoScroll() {
  if (!autoScrollPaused_) return;
  autoScrollPaused_ = false;
  FollowLatestItem();
}

void JsonLogListController::ShowContextMenu(int rowIndex, int x, int y) {
  if (!list_ || !GetEntry(rowIndex)) return;

  wxMenu menu;
  const int copyId = wxWindow::NewControlId();
  const int detailId = wxWindow::NewControlId();
  menu.Append(copyId,
              wxui::Utf8ToWxString(
                  LocalizedCopy("复制数据", "複製資料", "Copy Data")));
  menu.Append(detailId,
              wxui::Utf8ToWxString(LocalizedCopy("查看详细信息",
                                                 "查看詳細資訊",
                                                 "View Details")));
  menu.Bind(wxEVT_MENU,
            [this, rowIndex](wxCommandEvent &) { CopyEntry(rowIndex); },
            copyId);
  menu.Bind(wxEVT_MENU,
            [this, rowIndex](wxCommandEvent &) { ShowDetails(rowIndex); },
            detailId);

  if (auto *manager = list_->GetManager()) {
    manager->PopupMenu(&menu, wxPoint(x, y));
  } else if (owner_) {
    owner_->PopupMenu(&menu);
  }
}

void JsonLogListController::ShowDetails(int rowIndex) {
  const JsonLogEntry *entry = GetEntry(rowIndex);
  if (!entry || !owner_) return;

  BroLogDetail broLogDetail;
  if (TryParseBroLogDetail(DataForEntry(*entry), &broLogDetail)) {
    BroLogDetailDialog dialog(owner_, std::move(broLogDetail));
    dialog.ShowModal();
    return;
  }

  JsonDetailDialog dialog(owner_, *entry);
  dialog.ShowModal();
}

void JsonLogListController::CopyEntry(int rowIndex) {
  const JsonLogEntry *entry = GetEntry(rowIndex);
  if (!entry) return;

  SetStatus(CopyTextToClipboard(DataForEntry(*entry))
                ? LocalizedCopy("日志数据已复制。", "日誌資料已複製。",
                                "Log data copied.")
                : LocalizedCopy("复制失败，剪贴板不可用。",
                                "複製失敗，剪貼簿不可用。",
                                "Copy failed: clipboard is unavailable."));
}

void JsonLogListController::SetStatus(const std::string &text) {
  if (statusLabel_) {
    statusLabel_->SetText(text);
  }
}

} // namespace brostu
