#include "compat/logger.hpp"
#include "compat/file_opener.hpp"

namespace duckdb {
inline namespace httpfs_stable {

static LogLevel ParseLevel(const string &text) {
	auto level = StringUtil::Upper(text);
	if (level == "TRACE") {
		return LogLevel::LOG_TRACE;
	}
	if (level == "DEBUG") {
		return LogLevel::LOG_DEBUG;
	}
	if (level == "WARN" || level == "WARNING") {
		return LogLevel::LOG_WARNING;
	}
	if (level == "ERROR") {
		return LogLevel::LOG_ERROR;
	}
	if (level == "FATAL") {
		return LogLevel::LOG_FATAL;
	}
	return LogLevel::LOG_INFO;
}

static set<string> ParseTypes(const string &text) {
	set<string> result;
	for (auto &type : StringUtil::Split(text, ',')) {
		StringUtil::Trim(type);
		if (!type.empty()) {
			result.insert(StringUtil::Lower(type));
		}
	}
	return result;
}

namespace {

//! Hands the entries threads without a client recorded to the engine when the query of the client ends
class LogFlushState : public cxx::ContextState {
public:
	//! Kept until the query ends: the files of a query are closed before it ends, with entries still unwritten
	void Add(const shared_ptr<Logger> &logger) {
		lock_guard<mutex> guard(lock);
		loggers.push_back(logger);
	}

	void OnQueryEnd(cxx::Context &context, std::optional<std::string_view>) override {
		vector<shared_ptr<Logger>> pending;
		{
			lock_guard<mutex> guard(lock);
			pending.swap(loggers);
		}
		for (auto &logger : pending) {
			try {
				logger->Flush(context);
			} catch (...) { // NOLINT: nothing to do about a log that cannot be written
			}
		}
	}

private:
	mutex lock;
	vector<shared_ptr<Logger>> loggers;
};

} // namespace

shared_ptr<Logger> Logger::Create(cxx::Context &context) {
	auto result = make_shared_ptr<Logger>();
	bool enabled = false;
	FileOpener::TryGetSetting(context, "enable_logging", enabled);
	result->enabled = enabled;
	string level;
	if (FileOpener::TryGetSetting(context, "logging_level", level)) {
		result->threshold = ParseLevel(level);
	}
	string types;
	if (FileOpener::TryGetSetting(context, "enabled_log_types", types)) {
		result->enabled_types = ParseTypes(types);
	}
	types.clear();
	if (FileOpener::TryGetSetting(context, "disabled_log_types", types)) {
		result->disabled_types = ParseTypes(types);
	}
	// only a connection has queries to end
	if (result->enabled && context.GetScope() == cxx::ContextScope::CONNECTION) {
		auto &state = context.GetOrCreateState<LogFlushState>("httpfs_log_flush",
		                                                      [](cxx::Context &) { return new LogFlushState(); });
		state.Add(result);
	}
	return result;
}

bool Logger::ShouldLog(const char *type, LogLevel level) const {
	if (!enabled) {
		return false;
	}
	auto lower = StringUtil::Lower(type);
	if (disabled_types.count(lower)) {
		return false;
	}
	if (!enabled_types.empty()) {
		return enabled_types.count(lower) > 0;
	}
	return static_cast<uint32_t>(level) >= static_cast<uint32_t>(threshold);
}

void Logger::WriteLog(const char *type, LogLevel level, const string &message) {
	lock_guard<mutex> guard(lock);
	entries.push_back({type, level, message});
}

void Logger::Flush(cxx::Context &context) {
	vector<Entry> pending;
	{
		lock_guard<mutex> guard(lock);
		pending.swap(entries);
	}
	for (auto &entry : pending) {
		context.Log(entry.level, entry.message, entry.type);
	}
}

static string JSONEscape(const string &text) {
	string result;
	for (char c : text) {
		switch (c) {
		case '"':
			result += "\\\"";
			break;
		case '\\':
			result += "\\\\";
			break;
		case '\n':
			result += "\\n";
			break;
		case '\r':
			result += "\\r";
			break;
		case '\t':
			result += "\\t";
			break;
		default:
			result += c;
		}
	}
	return result;
}

string FileSystemLogType::ConstructLogMessage(const string &fs, const string &path, const string &op, int64_t bytes,
                                              idx_t pos) {
	return StringUtil::Format("{\"fs\":\"%s\",\"path\":\"%s\",\"op\":\"%s\",\"bytes\":\"%lld\",\"pos\":\"%llu\"}", fs,
	                          JSONEscape(path), op, bytes, pos);
}

string FileSystemLogType::ConstructLogMessage(const string &fs, const string &path, const string &op) {
	return StringUtil::Format("{\"fs\":\"%s\",\"path\":\"%s\",\"op\":\"%s\"}", fs, JSONEscape(path), op);
}

} // namespace httpfs_stable
} // namespace duckdb
