#pragma once

#include <cstddef>
#include <string>
#include <vector>

class wxWindow;

namespace wxui {
class Control;
class List;
} // namespace wxui

namespace brostu {

enum class JsonLogLevel {
  Info,
  Success,
  Warn,
  Error,
};

struct JsonLogEntry {
  std::string time;
  std::string code;
  std::string codeName;
  std::string eventId;
  std::string eventName;
  std::string reportLog;
  std::string summary;
  std::string messageDetail;
  std::string detail;
  std::string rawJson;
  JsonLogLevel level = JsonLogLevel::Info;
};

JsonLogEntry MakeJsonLogEntry(const std::string &time,
                              const std::string &text,
                              const std::string &rawJson,
                              const std::string &defaultEvent,
                              JsonLogLevel level = JsonLogLevel::Info);

class JsonLogListController {
public:
  void Attach(wxWindow *owner, wxui::List *list,
              wxui::Control *statusLabel = nullptr);
  void SetMaxRows(std::size_t maxRows);
  void Clear();
  void Append(JsonLogEntry entry);
  void SetFilterKeyword(std::string keyword);
  void SetShowReportLogsOnly(bool reportOnly);
  void ApplyLocalization();

  [[nodiscard]] std::size_t Size() const { return entries_.size(); }
  [[nodiscard]] bool Empty() const { return entries_.empty(); }
  [[nodiscard]] const JsonLogEntry *GetEntry(int rowIndex) const;

private:
  void RebuildList();
  void FollowLatestItem();
  void PreserveCurrentItem(std::size_t previousEntryIndex, int previousTop,
                           int previousScroll);
  void PauseAutoScroll();
  void ResumeAutoScroll();
  void ShowContextMenu(int rowIndex, int x, int y);
  void ShowDetails(int rowIndex);
  void CopyEntry(int rowIndex);
  void SetStatus(const std::string &text);

  wxWindow *owner_ = nullptr;
  wxui::List *list_ = nullptr;
  wxui::Control *statusLabel_ = nullptr;
  std::size_t maxRows_ = 128;
  std::vector<JsonLogEntry> entries_;
  std::vector<std::size_t> visibleEntryIndexes_;
  std::string filterKeyword_;
  bool showReportLogsOnly_ = true;
  bool autoScrollPaused_ = false;
};

} // namespace brostu
