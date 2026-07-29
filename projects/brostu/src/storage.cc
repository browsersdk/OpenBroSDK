#include "storage.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <system_error>

#include <sqlite3.h>

namespace brostu {
namespace {

std::string NowUtc() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto secondsPart = time_point_cast<seconds>(now);
  const auto millis = duration_cast<milliseconds>(now - secondsPart).count();
  const std::time_t raw = system_clock::to_time_t(secondsPart);
  std::tm tm{};
#if defined(_WIN32) || defined(_WIN64)
  gmtime_s(&tm, &raw);
#else
  gmtime_r(&raw, &tm);
#endif
  std::ostringstream oss;
  oss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S") << '.'
      << std::setw(3) << std::setfill('0') << millis << 'Z';
  return oss.str();
}

void SetSqliteError(sqlite3 *db, const std::string &prefix,
                    std::string *errorMessage) {
  if (!errorMessage) return;
  const char *message = db ? sqlite3_errmsg(db) : "sqlite database is not open";
  *errorMessage = prefix.empty() ? message : prefix + ": " + message;
}

bool ExecSql(sqlite3 *db, const char *sql, std::string *errorMessage) {
  char *error = nullptr;
  const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &error);
  if (rc == SQLITE_OK) {
    return true;
  }
  if (errorMessage) {
    *errorMessage = error ? error : sqlite3_errmsg(db);
  }
  sqlite3_free(error);
  return false;
}

class Statement final {
public:
  Statement(sqlite3 *db, const char *sql, std::string *errorMessage)
      : db_(db) {
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt_, nullptr) != SQLITE_OK) {
      SetSqliteError(db_, "sqlite prepare failed", errorMessage);
    }
  }

  ~Statement() {
    if (stmt_) {
      sqlite3_finalize(stmt_);
    }
  }

  Statement(const Statement &) = delete;
  Statement &operator=(const Statement &) = delete;

  explicit operator bool() const { return stmt_ != nullptr; }
  sqlite3_stmt *get() const { return stmt_; }

private:
  sqlite3 *db_ = nullptr;
  sqlite3_stmt *stmt_ = nullptr;
};

bool BindText(sqlite3_stmt *stmt, int index, const std::string &value) {
  return sqlite3_bind_text(stmt, index, value.c_str(),
                           static_cast<int>(value.size()),
                           SQLITE_TRANSIENT) == SQLITE_OK;
}

std::string ColumnText(sqlite3_stmt *stmt, int index) {
  const auto *text =
      reinterpret_cast<const char *>(sqlite3_column_text(stmt, index));
  const int bytes = sqlite3_column_bytes(stmt, index);
  return text && bytes > 0 ? std::string(text, static_cast<std::size_t>(bytes))
                           : std::string{};
}

bool StepDone(sqlite3 *db, sqlite3_stmt *stmt, std::string *errorMessage) {
  const int rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE) {
    return true;
  }
  SetSqliteError(db, "sqlite step failed", errorMessage);
  return false;
}

bool BindNullableBool(sqlite3_stmt *stmt, int index, bool hasValue,
                      bool value) {
  if (!hasValue) return sqlite3_bind_null(stmt, index) == SQLITE_OK;
  return sqlite3_bind_int(stmt, index, value ? 1 : 0) == SQLITE_OK;
}

bool BindNullableInt(sqlite3_stmt *stmt, int index, bool hasValue, int value) {
  if (!hasValue) return sqlite3_bind_null(stmt, index) == SQLITE_OK;
  return sqlite3_bind_int(stmt, index, value) == SQLITE_OK;
}

bool TableHasColumn(sqlite3 *db, const char *tableName,
                    const char *columnName, std::string *errorMessage) {
  std::string sql = "PRAGMA table_info(";
  sql += tableName;
  sql += ");";
  Statement stmt(db, sql.c_str(), errorMessage);
  if (!stmt) return false;

  for (;;) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW) {
      if (ColumnText(stmt.get(), 1) == columnName) {
        return true;
      }
      continue;
    }
    if (rc == SQLITE_DONE) {
      return false;
    }
    SetSqliteError(db, "failed to inspect sqlite table", errorMessage);
    return false;
  }
}

bool EnsureColumn(sqlite3 *db, const char *tableName, const char *columnName,
                  const char *definition, std::string *errorMessage) {
  std::string inspectError;
  if (TableHasColumn(db, tableName, columnName, &inspectError)) {
    return true;
  }
  if (!inspectError.empty()) {
    if (errorMessage) *errorMessage = inspectError;
    return false;
  }

  std::string sql = "ALTER TABLE ";
  sql += tableName;
  sql += " ADD COLUMN ";
  sql += columnName;
  sql += ' ';
  sql += definition;
  sql += ';';
  return ExecSql(db, sql.c_str(), errorMessage);
}

} // namespace

AppDatabase &AppDatabase::Get() {
  static AppDatabase instance;
  return instance;
}

AppDatabase::~AppDatabase() {
  std::lock_guard<std::mutex> lock(mtx_);
  CloseLocked();
}

bool AppDatabase::Open(const dispatch::path::Path &dbPath,
                       std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (db_ && db_path_ == dbPath) {
    return true;
  }

  CloseLocked();

  std::error_code ec;
  const auto parent = dbPath.parent_path();
  if (!parent.empty()) {
    dispatch::path::CreateDirectories(parent, &ec);
    if (ec) {
      if (errorMessage) {
        *errorMessage = "failed to create sqlite directory: " + ec.message();
      }
      return false;
    }
  }

  sqlite3 *raw = nullptr;
  const std::string path = dispatch::path::ToUtf8(dbPath);
  const int rc = sqlite3_open_v2(path.c_str(), &raw,
                                 SQLITE_OPEN_READWRITE |
                                     SQLITE_OPEN_CREATE |
                                     SQLITE_OPEN_FULLMUTEX,
                                 nullptr);
  if (rc != SQLITE_OK) {
    SetSqliteError(raw, "failed to open sqlite database", errorMessage);
    if (raw) sqlite3_close(raw);
    return false;
  }

  db_ = raw;
  db_path_ = dbPath;
  sqlite3_busy_timeout(db_, 5000);

  const char *schemaSql = R"SQL(
PRAGMA journal_mode=WAL;
PRAGMA synchronous=NORMAL;
PRAGMA foreign_keys=ON;

CREATE TABLE IF NOT EXISTS schema_meta (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL,
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS settings (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL,
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS ui_logs (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  created_at TEXT NOT NULL,
  source TEXT NOT NULL DEFAULT '',
  level INTEGER NOT NULL DEFAULT 0,
  text TEXT NOT NULL DEFAULT '',
  raw_json TEXT NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS idx_ui_logs_created_at ON ui_logs(created_at);

CREATE TABLE IF NOT EXISTS runtime_events (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  created_at TEXT NOT NULL,
  source TEXT NOT NULL DEFAULT '',
  action TEXT NOT NULL DEFAULT '',
  title TEXT NOT NULL DEFAULT '',
  env_id TEXT NOT NULL DEFAULT '',
  request_json TEXT NOT NULL DEFAULT '',
  response_json TEXT NOT NULL DEFAULT '',
  ok INTEGER,
  code INTEGER,
  message TEXT NOT NULL DEFAULT '',
  raw_json TEXT NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS idx_runtime_events_created_at
  ON runtime_events(created_at);
CREATE INDEX IF NOT EXISTS idx_runtime_events_env_id
  ON runtime_events(env_id);

CREATE TABLE IF NOT EXISTS environments (
  env_id TEXT PRIMARY KEY,
  name TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL DEFAULT '',
  kernel TEXT NOT NULL DEFAULT '',
  proxy TEXT NOT NULL DEFAULT '',
  customer TEXT NOT NULL DEFAULT '',
  created_at_remote TEXT NOT NULL DEFAULT '',
  updated_at_remote TEXT NOT NULL DEFAULT '',
  data_json TEXT NOT NULL DEFAULT '',
  cookies_json TEXT NOT NULL DEFAULT '',
  cookies_updated_at TEXT NOT NULL DEFAULT '',
  local_remark TEXT NOT NULL DEFAULT '',
  last_operated_at TEXT NOT NULL DEFAULT '',
  source TEXT NOT NULL DEFAULT '',
  first_seen_at TEXT NOT NULL,
  last_seen_at TEXT NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_environments_last_seen_at
  ON environments(last_seen_at);

CREATE TABLE IF NOT EXISTS environment_snapshots (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  env_id TEXT NOT NULL DEFAULT '',
  captured_at TEXT NOT NULL,
  source TEXT NOT NULL DEFAULT '',
  data_json TEXT NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS idx_environment_snapshots_env_id
  ON environment_snapshots(env_id);

INSERT INTO schema_meta(key, value, updated_at)
VALUES('schema_version', '2', strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))
ON CONFLICT(key) DO UPDATE SET
  value = excluded.value,
  updated_at = excluded.updated_at;
)SQL";

  if (!ExecSql(db_, schemaSql, errorMessage)) {
    CloseLocked();
    return false;
  }

  if (!EnsureColumn(db_, "environments", "cookies_json",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "cookies_updated_at",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "local_remark",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "last_operated_at",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "update_request_json",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "update_request_updated_at",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "open_request_json",
                    "TEXT NOT NULL DEFAULT ''", errorMessage) ||
      !EnsureColumn(db_, "environments", "open_request_updated_at",
                    "TEXT NOT NULL DEFAULT ''", errorMessage)) {
    CloseLocked();
    return false;
  }

  return true;
}

void AppDatabase::Close() {
  std::lock_guard<std::mutex> lock(mtx_);
  CloseLocked();
}

bool AppDatabase::IsOpen() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return db_ != nullptr;
}

dispatch::path::Path AppDatabase::GetPath() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return db_path_;
}

std::optional<std::string>
AppDatabase::GetSetting(const std::string &key, std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(db_, "SELECT value FROM settings WHERE key = ?1;",
                 errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, key)) {
    SetSqliteError(db_, "failed to bind setting key", errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    return ColumnText(stmt.get(), 0);
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read setting", errorMessage);
  }
  return std::nullopt;
}

std::unordered_map<std::string, std::string>
AppDatabase::GetSettingsByPrefix(const std::string &prefix,
                                 std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  std::unordered_map<std::string, std::string> result;
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return result;
  }

  Statement stmt(
      db_,
      "SELECT key, value FROM settings WHERE key LIKE ?1 ORDER BY key;",
      errorMessage);
  const std::string pattern = prefix + "%";
  if (!stmt || !BindText(stmt.get(), 1, pattern)) {
    SetSqliteError(db_, "failed to bind setting prefix", errorMessage);
    return result;
  }

  for (;;) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW) {
      result[ColumnText(stmt.get(), 0)] = ColumnText(stmt.get(), 1);
      continue;
    }
    if (rc != SQLITE_DONE) {
      SetSqliteError(db_, "failed to read settings", errorMessage);
    }
    return result;
  }
}

bool AppDatabase::SetSetting(const std::string &key,
                             const std::string &value,
                             std::string *errorMessage) {
  return SetSettings({{key, value}}, errorMessage);
}

bool AppDatabase::SetSettings(
    const std::vector<std::pair<std::string, std::string>> &settings,
    std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }
  if (settings.empty()) return true;

  if (!ExecSql(db_, "BEGIN IMMEDIATE;", errorMessage)) {
    return false;
  }

  Statement stmt(
      db_,
      "INSERT INTO settings(key, value, updated_at) VALUES(?1, ?2, ?3) "
      "ON CONFLICT(key) DO UPDATE SET "
      "value = excluded.value, updated_at = excluded.updated_at;",
      errorMessage);
  if (!stmt) {
    ExecSql(db_, "ROLLBACK;", nullptr);
    return false;
  }

  const std::string updatedAt = NowUtc();
  for (const auto &[key, value] : settings) {
    sqlite3_reset(stmt.get());
    sqlite3_clear_bindings(stmt.get());
    if (!BindText(stmt.get(), 1, key) || !BindText(stmt.get(), 2, value) ||
        !BindText(stmt.get(), 3, updatedAt) ||
        !StepDone(db_, stmt.get(), errorMessage)) {
      ExecSql(db_, "ROLLBACK;", nullptr);
      return false;
    }
  }

  if (!ExecSql(db_, "COMMIT;", errorMessage)) {
    ExecSql(db_, "ROLLBACK;", nullptr);
    return false;
  }
  return true;
}

bool AppDatabase::AppendLog(const std::string &source,
                            const std::string &text,
                            const std::string &rawJson, int level,
                            std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  Statement stmt(
      db_,
      "INSERT INTO ui_logs(created_at, source, level, text, raw_json) "
      "VALUES(?1, ?2, ?3, ?4, ?5);",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, NowUtc()) ||
      !BindText(stmt.get(), 2, source) ||
      sqlite3_bind_int(stmt.get(), 3, level) != SQLITE_OK ||
      !BindText(stmt.get(), 4, text) || !BindText(stmt.get(), 5, rawJson)) {
    SetSqliteError(db_, "failed to bind ui log", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

bool AppDatabase::AppendRuntimeEvent(const RuntimeEvent &event,
                                     std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  Statement stmt(
      db_,
      "INSERT INTO runtime_events("
      "created_at, source, action, title, env_id, request_json, "
      "response_json, ok, code, message, raw_json) "
      "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11);",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, NowUtc()) ||
      !BindText(stmt.get(), 2, event.source) ||
      !BindText(stmt.get(), 3, event.action) ||
      !BindText(stmt.get(), 4, event.title) ||
      !BindText(stmt.get(), 5, event.envId) ||
      !BindText(stmt.get(), 6, event.requestJson) ||
      !BindText(stmt.get(), 7, event.responseJson) ||
      !BindNullableBool(stmt.get(), 8, event.hasOk, event.ok) ||
      !BindNullableInt(stmt.get(), 9, event.hasCode, event.code) ||
      !BindText(stmt.get(), 10, event.message) ||
      !BindText(stmt.get(), 11, event.rawJson)) {
    SetSqliteError(db_, "failed to bind runtime event", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

bool AppDatabase::UpsertEnvironment(const EnvironmentRecord &record,
                                    std::string *errorMessage) {
  if (record.envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, name, status, kernel, proxy, customer, created_at_remote, "
      "updated_at_remote, data_json, cookies_json, source, first_seen_at, "
      "last_seen_at) "
      "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "name = CASE WHEN excluded.name != '' THEN excluded.name ELSE environments.name END, "
      "status = CASE WHEN excluded.status != '' THEN excluded.status ELSE environments.status END, "
      "kernel = CASE WHEN excluded.kernel != '' THEN excluded.kernel ELSE environments.kernel END, "
      "proxy = CASE WHEN excluded.proxy != '' THEN excluded.proxy ELSE environments.proxy END, "
      "customer = CASE WHEN excluded.customer != '' THEN excluded.customer ELSE environments.customer END, "
      "created_at_remote = CASE WHEN excluded.created_at_remote != '' THEN excluded.created_at_remote ELSE environments.created_at_remote END, "
      "updated_at_remote = CASE WHEN excluded.updated_at_remote != '' THEN excluded.updated_at_remote ELSE environments.updated_at_remote END, "
      "data_json = CASE WHEN excluded.data_json != '' THEN excluded.data_json ELSE environments.data_json END, "
      "cookies_json = CASE WHEN excluded.cookies_json != '' THEN excluded.cookies_json ELSE environments.cookies_json END, "
      "cookies_updated_at = CASE WHEN excluded.cookies_json != '' THEN excluded.last_seen_at ELSE environments.cookies_updated_at END, "
      "source = CASE WHEN excluded.source != '' THEN excluded.source ELSE environments.source END, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  const std::string now = NowUtc();
  if (!stmt || !BindText(stmt.get(), 1, record.envId) ||
      !BindText(stmt.get(), 2, record.name) ||
      !BindText(stmt.get(), 3, record.status) ||
      !BindText(stmt.get(), 4, record.kernel) ||
      !BindText(stmt.get(), 5, record.proxy) ||
      !BindText(stmt.get(), 6, record.customer) ||
      !BindText(stmt.get(), 7, record.createdAt) ||
      !BindText(stmt.get(), 8, record.updatedAt) ||
      !BindText(stmt.get(), 9, record.dataJson) ||
      !BindText(stmt.get(), 10, record.cookiesJson) ||
      !BindText(stmt.get(), 11, record.source) ||
      !BindText(stmt.get(), 12, now) || !BindText(stmt.get(), 13, now)) {
    SetSqliteError(db_, "failed to bind environment record", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::optional<AppDatabase::EnvironmentRecord>
AppDatabase::GetEnvironment(const std::string &envId,
                            std::string *errorMessage) {
  if (envId.empty()) {
    return std::nullopt;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(
      db_,
      "SELECT env_id, name, status, kernel, proxy, customer, "
      "created_at_remote, updated_at_remote, data_json, cookies_json, "
      "local_remark, source "
      "FROM environments WHERE env_id=?1;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId)) {
    SetSqliteError(db_, "failed to bind environment query", errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    EnvironmentRecord record;
    record.envId = ColumnText(stmt.get(), 0);
    record.name = ColumnText(stmt.get(), 1);
    record.status = ColumnText(stmt.get(), 2);
    record.kernel = ColumnText(stmt.get(), 3);
    record.proxy = ColumnText(stmt.get(), 4);
    record.customer = ColumnText(stmt.get(), 5);
    record.createdAt = ColumnText(stmt.get(), 6);
    record.updatedAt = ColumnText(stmt.get(), 7);
    record.dataJson = ColumnText(stmt.get(), 8);
    record.cookiesJson = ColumnText(stmt.get(), 9);
    record.localRemark = ColumnText(stmt.get(), 10);
    record.source = ColumnText(stmt.get(), 11);
    return record;
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read environment", errorMessage);
  }
  return std::nullopt;
}

bool AppDatabase::DeleteEnvironment(const std::string &envId,
                                    std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  if (!ExecSql(db_, "BEGIN IMMEDIATE;", errorMessage)) {
    return false;
  }
  auto rollback = [this] { ExecSql(db_, "ROLLBACK;", nullptr); };

  {
    Statement snapshotStmt(
        db_, "DELETE FROM environment_snapshots WHERE env_id=?1;",
        errorMessage);
    if (!snapshotStmt || !BindText(snapshotStmt.get(), 1, envId) ||
        !StepDone(db_, snapshotStmt.get(), errorMessage)) {
      rollback();
      return false;
    }
  }

  {
    Statement environmentStmt(db_, "DELETE FROM environments WHERE env_id=?1;",
                              errorMessage);
    if (!environmentStmt || !BindText(environmentStmt.get(), 1, envId) ||
        !StepDone(db_, environmentStmt.get(), errorMessage)) {
      rollback();
      return false;
    }
  }

  if (!ExecSql(db_, "COMMIT;", errorMessage)) {
    rollback();
    return false;
  }
  return true;
}

bool AppDatabase::TouchEnvironmentOperation(const std::string &envId,
                                            std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  const std::string now = NowUtc();
  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, last_operated_at, source, first_seen_at, last_seen_at) "
      "VALUES(?1, ?2, 'UserOperation', ?2, ?2) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "last_operated_at = excluded.last_operated_at, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, now)) {
    SetSqliteError(db_, "failed to bind environment operation time",
                   errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::vector<AppDatabase::EnvironmentRecord>
AppDatabase::GetRecentOperatedEnvironments(int limit,
                                           std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  std::vector<EnvironmentRecord> result;
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return result;
  }
  if (limit <= 0)
    return result;

  Statement stmt(
      db_,
      "SELECT env_id, name, status, kernel, proxy, customer, "
      "created_at_remote, updated_at_remote, data_json, cookies_json, "
      "local_remark, source "
      "FROM environments WHERE last_operated_at != '' "
      "ORDER BY last_operated_at DESC LIMIT ?1;",
      errorMessage);
  if (!stmt || sqlite3_bind_int(stmt.get(), 1, limit) != SQLITE_OK) {
    SetSqliteError(db_, "failed to bind recent operated environments query",
                   errorMessage);
    return result;
  }

  for (;;) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW) {
      EnvironmentRecord record;
      record.envId = ColumnText(stmt.get(), 0);
      record.name = ColumnText(stmt.get(), 1);
      record.status = ColumnText(stmt.get(), 2);
      record.kernel = ColumnText(stmt.get(), 3);
      record.proxy = ColumnText(stmt.get(), 4);
      record.customer = ColumnText(stmt.get(), 5);
      record.createdAt = ColumnText(stmt.get(), 6);
      record.updatedAt = ColumnText(stmt.get(), 7);
      record.dataJson = ColumnText(stmt.get(), 8);
      record.cookiesJson = ColumnText(stmt.get(), 9);
      record.localRemark = ColumnText(stmt.get(), 10);
      record.source = ColumnText(stmt.get(), 11);
      result.push_back(std::move(record));
      continue;
    }
    if (rc != SQLITE_DONE) {
      SetSqliteError(db_, "failed to read recent operated environments",
                     errorMessage);
    }
    return result;
  }
}

std::unordered_map<std::string, std::string>
AppDatabase::GetEnvironmentOperationTimes(std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  std::unordered_map<std::string, std::string> result;
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return result;
  }

  Statement stmt(
      db_,
      "SELECT env_id, last_operated_at FROM environments "
      "WHERE last_operated_at != '' ORDER BY last_operated_at DESC;",
      errorMessage);
  if (!stmt) {
    return result;
  }

  for (;;) {
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW) {
      result[ColumnText(stmt.get(), 0)] = ColumnText(stmt.get(), 1);
      continue;
    }
    if (rc != SQLITE_DONE) {
      SetSqliteError(db_, "failed to read environment operation times",
                     errorMessage);
    }
    return result;
  }
}

int AppDatabase::PruneEnvironmentsNotIn(
    const std::unordered_set<std::string> &envIds,
    std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return -1;
  }

  if (!ExecSql(db_, "BEGIN IMMEDIATE;", errorMessage)) {
    return -1;
  }

  auto rollback = [this] { ExecSql(db_, "ROLLBACK;", nullptr); };

  if (!ExecSql(db_,
               "CREATE TEMP TABLE IF NOT EXISTS online_environment_ids("
               "env_id TEXT PRIMARY KEY) WITHOUT ROWID;",
               errorMessage) ||
      !ExecSql(db_, "DELETE FROM online_environment_ids;", errorMessage)) {
    rollback();
    return -1;
  }

  {
    Statement insertStmt(
        db_,
        "INSERT OR IGNORE INTO online_environment_ids(env_id) VALUES(?1);",
        errorMessage);
    if (!insertStmt) {
      rollback();
      return -1;
    }

    for (const auto &envId : envIds) {
      if (envId.empty()) {
        continue;
      }
      sqlite3_reset(insertStmt.get());
      sqlite3_clear_bindings(insertStmt.get());
      if (!BindText(insertStmt.get(), 1, envId) ||
          !StepDone(db_, insertStmt.get(), errorMessage)) {
        rollback();
        return -1;
      }
    }
  }

  int removed = 0;
  {
    Statement countStmt(
        db_,
        "SELECT COUNT(*) FROM environments "
        "WHERE NOT EXISTS (SELECT 1 FROM online_environment_ids "
        "WHERE online_environment_ids.env_id = environments.env_id);",
        errorMessage);
    if (!countStmt) {
      rollback();
      return -1;
    }
    const int rc = sqlite3_step(countStmt.get());
    if (rc == SQLITE_ROW) {
      removed = sqlite3_column_int(countStmt.get(), 0);
    } else if (rc != SQLITE_DONE) {
      SetSqliteError(db_, "failed to count stale environments", errorMessage);
      rollback();
      return -1;
    }
  }

  if (!ExecSql(db_,
               "DELETE FROM environment_snapshots "
               "WHERE NOT EXISTS (SELECT 1 FROM online_environment_ids "
               "WHERE online_environment_ids.env_id = environment_snapshots.env_id);",
               errorMessage) ||
      !ExecSql(db_,
               "DELETE FROM environments "
               "WHERE NOT EXISTS (SELECT 1 FROM online_environment_ids "
               "WHERE online_environment_ids.env_id = environments.env_id);",
               errorMessage) ||
      !ExecSql(db_, "DELETE FROM online_environment_ids;", errorMessage)) {
    rollback();
    return -1;
  }

  if (!ExecSql(db_, "COMMIT;", errorMessage)) {
    rollback();
    return -1;
  }
  return removed;
}

bool AppDatabase::SaveEnvironmentCookies(const std::string &envId,
                                         const std::string &cookiesJson,
                                         std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  const std::string now = NowUtc();
  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, cookies_json, cookies_updated_at, source, first_seen_at, "
      "last_seen_at) "
      "VALUES(?1, ?2, ?3, 'CookiesStorageCallback', ?3, ?3) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "cookies_json = excluded.cookies_json, "
      "cookies_updated_at = excluded.cookies_updated_at, "
      "source = CASE WHEN environments.source = '' THEN excluded.source ELSE environments.source END, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, cookiesJson) ||
      !BindText(stmt.get(), 3, now)) {
    SetSqliteError(db_, "failed to bind environment cookies", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::optional<std::string>
AppDatabase::GetEnvironmentCookies(const std::string &envId,
                                   std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(db_,
                 "SELECT cookies_json FROM environments WHERE env_id = ?1;",
                 errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId)) {
    SetSqliteError(db_, "failed to bind environment cookies query",
                   errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    return ColumnText(stmt.get(), 0);
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read environment cookies", errorMessage);
  }
  return std::nullopt;
}

bool AppDatabase::SaveEnvironmentUpdateRequest(
    const std::string &envId, const std::string &requestJson,
    std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  const std::string now = NowUtc();
  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, update_request_json, update_request_updated_at, source, "
      "first_seen_at, last_seen_at) "
      "VALUES(?1, ?2, ?3, 'EnvUpdate', ?3, ?3) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "update_request_json = excluded.update_request_json, "
      "update_request_updated_at = excluded.update_request_updated_at, "
      "source = CASE WHEN environments.source = '' THEN excluded.source ELSE environments.source END, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, requestJson) ||
      !BindText(stmt.get(), 3, now)) {
    SetSqliteError(db_, "failed to bind environment update request",
                   errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::optional<std::string> AppDatabase::GetEnvironmentUpdateRequest(
    const std::string &envId, std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(
      db_,
      "SELECT update_request_json FROM environments WHERE env_id = ?1;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId)) {
    SetSqliteError(db_, "failed to bind environment update request query",
                   errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    return ColumnText(stmt.get(), 0);
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read environment update request",
                   errorMessage);
  }
  return std::nullopt;
}

bool AppDatabase::SaveEnvironmentRemark(const std::string &envId,
                                        const std::string &remark,
                                        std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  const std::string now = NowUtc();
  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, local_remark, source, first_seen_at, last_seen_at) "
      "VALUES(?1, ?2, 'LocalRemark', ?3, ?3) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "local_remark = excluded.local_remark, "
      "source = CASE WHEN environments.source = '' THEN excluded.source ELSE environments.source END, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, remark) || !BindText(stmt.get(), 3, now)) {
    SetSqliteError(db_, "failed to bind environment remark", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::optional<std::string>
AppDatabase::GetEnvironmentRemark(const std::string &envId,
                                  std::string *errorMessage) {
  if (envId.empty()) {
    return std::nullopt;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(
      db_, "SELECT local_remark FROM environments WHERE env_id = ?1;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId)) {
    SetSqliteError(db_, "failed to bind environment remark query",
                   errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    return ColumnText(stmt.get(), 0);
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read environment remark", errorMessage);
  }
  return std::nullopt;
}

bool AppDatabase::SaveEnvironmentOpenRequest(const std::string &envId,
                                             const std::string &requestJson,
                                             std::string *errorMessage) {
  if (envId.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  const std::string now = NowUtc();
  Statement stmt(
      db_,
      "INSERT INTO environments("
      "env_id, open_request_json, open_request_updated_at, source, "
      "first_seen_at, last_seen_at) "
      "VALUES(?1, ?2, ?3, 'BrowserOpen', ?3, ?3) "
      "ON CONFLICT(env_id) DO UPDATE SET "
      "open_request_json = excluded.open_request_json, "
      "open_request_updated_at = excluded.open_request_updated_at, "
      "source = CASE WHEN environments.source = '' THEN excluded.source ELSE environments.source END, "
      "last_seen_at = excluded.last_seen_at;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, requestJson) ||
      !BindText(stmt.get(), 3, now)) {
    SetSqliteError(db_, "failed to bind environment open request",
                   errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

std::optional<std::string> AppDatabase::GetEnvironmentOpenRequest(
    const std::string &envId, std::string *errorMessage) {
  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return std::nullopt;
  }

  Statement stmt(
      db_,
      "SELECT open_request_json FROM environments WHERE env_id = ?1;",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId)) {
    SetSqliteError(db_, "failed to bind environment open request query",
                   errorMessage);
    return std::nullopt;
  }

  const int rc = sqlite3_step(stmt.get());
  if (rc == SQLITE_ROW) {
    return ColumnText(stmt.get(), 0);
  }
  if (rc != SQLITE_DONE) {
    SetSqliteError(db_, "failed to read environment open request",
                   errorMessage);
  }
  return std::nullopt;
}

bool AppDatabase::SaveEnvironmentSnapshot(const std::string &envId,
                                          const std::string &source,
                                          const std::string &dataJson,
                                          std::string *errorMessage) {
  if (envId.empty() || dataJson.empty()) {
    return true;
  }

  std::lock_guard<std::mutex> lock(mtx_);
  if (!db_) {
    if (errorMessage) *errorMessage = "sqlite database is not open";
    return false;
  }

  Statement stmt(
      db_,
      "INSERT INTO environment_snapshots("
      "env_id, captured_at, source, data_json) VALUES(?1, ?2, ?3, ?4);",
      errorMessage);
  if (!stmt || !BindText(stmt.get(), 1, envId) ||
      !BindText(stmt.get(), 2, NowUtc()) ||
      !BindText(stmt.get(), 3, source) ||
      !BindText(stmt.get(), 4, dataJson)) {
    SetSqliteError(db_, "failed to bind environment snapshot", errorMessage);
    return false;
  }
  return StepDone(db_, stmt.get(), errorMessage);
}

void AppDatabase::CloseLocked() {
  if (!db_) {
    db_path_.clear();
    return;
  }
  sqlite3_close(db_);
  db_ = nullptr;
  db_path_.clear();
}

} // namespace brostu
