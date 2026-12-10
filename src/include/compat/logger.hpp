#pragma once

#include "compat/common.hpp"
#include "compat/exception.hpp"
#include "compat/string_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

using LogLevel = cxx::LogLevel;

//! Entries are written by threads that have no client context (reads run without one), so they are buffered and
//! handed to the engine at the next callback that has one, and when a query ends, which keeps the logger of an
//! operation alive until then.
class Logger {
public:
	struct Entry {
		string type;
		LogLevel level;
		string message;
	};

	//! The logger of a context: what it records is decided by the logging settings the context sees right now
	static shared_ptr<Logger> Create(cxx::Context &context);

	bool ShouldLog(const char *type, LogLevel level) const;
	void WriteLog(const char *type, LogLevel level, const string &message);
	//! Hands what was recorded to the engine
	void Flush(cxx::Context &context);

private:
	bool enabled = false;
	LogLevel threshold = LogLevel::LOG_INFO;
	//! Empty means every type
	set<string> enabled_types;
	set<string> disabled_types;

	mutex lock;
	vector<Entry> entries;
};

struct BaseRequest;
struct HTTPResponse;

//! The structured message of the HTTP log type
struct HTTPLogType {
	static constexpr const char *NAME = "HTTP";
	static constexpr LogLevel LEVEL = LogLevel::LOG_DEBUG;
	static constexpr const char *REDACTED_VALUE = "<redacted>";
	static string ConstructLogMessage(BaseRequest &request, optional_ptr<HTTPResponse> response, bool redact_http_logs);
};

struct FileSystemLogType {
	static constexpr const char *NAME = "FileSystem";
	static constexpr LogLevel LEVEL = LogLevel::LOG_TRACE;
	static string ConstructLogMessage(const string &fs, const string &path, const string &op, int64_t bytes, idx_t pos);
	static string ConstructLogMessage(const string &fs, const string &path, const string &op);
};

//! Records an operation on a file, as the FileSystem log type
template <class HANDLE>
void LogFileSystemOperation(const HANDLE &handle, const char *op) {
	if (handle.logger && handle.logger->ShouldLog(FileSystemLogType::NAME, FileSystemLogType::LEVEL)) {
		handle.logger->WriteLog(FileSystemLogType::NAME, FileSystemLogType::LEVEL,
		                        FileSystemLogType::ConstructLogMessage(handle.file_system.GetName(), handle.path, op));
	}
}

template <class HANDLE>
void LogFileSystemOperation(const HANDLE &handle, const char *op, int64_t bytes, idx_t pos) {
	if (handle.logger && handle.logger->ShouldLog(FileSystemLogType::NAME, FileSystemLogType::LEVEL)) {
		handle.logger->WriteLog(
		    FileSystemLogType::NAME, FileSystemLogType::LEVEL,
		    FileSystemLogType::ConstructLogMessage(handle.file_system.GetName(), handle.path, op, bytes, pos));
	}
}

#define DUCKDB_LOG_FILE_SYSTEM_OPEN(handle)              duckdb::LogFileSystemOperation(handle, "OPEN")
#define DUCKDB_LOG_FILE_SYSTEM_READ(handle, bytes, pos)  duckdb::LogFileSystemOperation(handle, "READ", bytes, pos)
#define DUCKDB_LOG_FILE_SYSTEM_WRITE(handle, bytes, pos) duckdb::LogFileSystemOperation(handle, "WRITE", bytes, pos)
#define DUCKDB_LOG_FILE_SYSTEM_CLOSE(handle)             duckdb::LogFileSystemOperation(handle, "CLOSE")

//! Base of the log types of the extension
class LogType {
public:
	LogType(string name_p, LogLevel level_p) : name(std::move(name_p)), level(level_p) {
	}
	string name;
	LogLevel level;
};

#define DUCKDB_LOG_WARNING(logger, ...)                                                                                \
	do {                                                                                                               \
		if (logger) {                                                                                                  \
			(logger)->WriteLog("", duckdb::LogLevel::LOG_WARNING, duckdb::StringUtil::Format(__VA_ARGS__));            \
		}                                                                                                              \
	} while (false)
#define DUCKDB_LOG_INFO(logger, ...)                                                                                   \
	do {                                                                                                               \
		if (logger) {                                                                                                  \
			(logger)->WriteLog("", duckdb::LogLevel::LOG_INFO, duckdb::StringUtil::Format(__VA_ARGS__));               \
		}                                                                                                              \
	} while (false)

} // namespace httpfs_stable
} // namespace duckdb
