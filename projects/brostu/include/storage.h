#pragma once

#include <dispatch/path.hpp>

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct sqlite3;

namespace brostu {

class AppDatabase final {
public:
  struct RuntimeEvent final {
    std::string source;
    std::string action;
    std::string title;
    std::string envId;
    std::string requestJson;
    std::string responseJson;
    std::string message;
    std::string rawJson;
    bool hasOk = false;
    bool ok = false;
    bool hasCode = false;
    int code = 0;
  };

  struct EnvironmentRecord final {
    std::string envId;
    std::string name;
    std::string status;
    std::string kernel;
    std::string proxy;
    std::string customer;
    std::string createdAt;
    std::string updatedAt;
    std::string dataJson;
    std::string cookiesJson;
    std::string localRemark;
    std::string source;
  };

  static AppDatabase &Get();

  AppDatabase(const AppDatabase &) = delete;
  AppDatabase &operator=(const AppDatabase &) = delete;

  bool Open(const dispatch::path::Path &dbPath, std::string *errorMessage);
  void Close();
  bool IsOpen() const;
  dispatch::path::Path GetPath() const;

  std::optional<std::string> GetSetting(const std::string &key,
                                        std::string *errorMessage = nullptr);
  std::unordered_map<std::string, std::string>
  GetSettingsByPrefix(const std::string &prefix,
                      std::string *errorMessage = nullptr);
  bool SetSetting(const std::string &key, const std::string &value,
                  std::string *errorMessage = nullptr);
  bool SetSettings(
      const std::vector<std::pair<std::string, std::string>> &settings,
      std::string *errorMessage = nullptr);

  bool AppendLog(const std::string &source, const std::string &text,
                 const std::string &rawJson, int level,
                 std::string *errorMessage = nullptr);
  bool AppendRuntimeEvent(const RuntimeEvent &event,
                          std::string *errorMessage = nullptr);
  bool UpsertEnvironment(const EnvironmentRecord &record,
                         std::string *errorMessage = nullptr);
  std::optional<EnvironmentRecord>
  GetEnvironment(const std::string &envId,
                 std::string *errorMessage = nullptr);
  bool DeleteEnvironment(const std::string &envId,
                         std::string *errorMessage = nullptr);
  bool TouchEnvironmentOperation(const std::string &envId,
                                 std::string *errorMessage = nullptr);
  std::vector<EnvironmentRecord>
  GetRecentOperatedEnvironments(int limit,
                                std::string *errorMessage = nullptr);
  std::unordered_map<std::string, std::string>
  GetEnvironmentOperationTimes(std::string *errorMessage = nullptr);
  int PruneEnvironmentsNotIn(const std::unordered_set<std::string> &envIds,
                             std::string *errorMessage = nullptr);
  bool SaveEnvironmentCookies(const std::string &envId,
                              const std::string &cookiesJson,
                              std::string *errorMessage = nullptr);
  std::optional<std::string>
  GetEnvironmentCookies(const std::string &envId,
                        std::string *errorMessage = nullptr);
  bool SaveEnvironmentUpdateRequest(const std::string &envId,
                                    const std::string &requestJson,
                                    std::string *errorMessage = nullptr);
  std::optional<std::string>
  GetEnvironmentUpdateRequest(const std::string &envId,
                              std::string *errorMessage = nullptr);
  bool SaveEnvironmentRemark(const std::string &envId,
                             const std::string &remark,
                             std::string *errorMessage = nullptr);
  std::optional<std::string>
  GetEnvironmentRemark(const std::string &envId,
                       std::string *errorMessage = nullptr);
  bool SaveEnvironmentOpenRequest(const std::string &envId,
                                  const std::string &requestJson,
                                  std::string *errorMessage = nullptr);
  std::optional<std::string>
  GetEnvironmentOpenRequest(const std::string &envId,
                            std::string *errorMessage = nullptr);
  bool SaveEnvironmentSnapshot(const std::string &envId,
                               const std::string &source,
                               const std::string &dataJson,
                               std::string *errorMessage = nullptr);

private:
  AppDatabase() = default;
  ~AppDatabase();

  void CloseLocked();

  mutable std::mutex mtx_;
  sqlite3 *db_ = nullptr;
  dispatch::path::Path db_path_;
};

} // namespace brostu
