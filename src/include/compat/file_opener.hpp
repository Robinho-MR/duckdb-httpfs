#pragma once

#include "compat/common.hpp"
#include "compat/logger.hpp"

#include <functional>

namespace duckdb {
inline namespace httpfs_stable {

//! Hints that accompany a file, e.g. from the listing it came from
struct ExtendedOpenFileInfo {
	//! Named hints: "etag", "last_modified" (microseconds), "file_size", "s3_region", "secret"
	unordered_map<string, string> options;

	bool TryGetSecretName(string &result) const {
		auto entry = options.find("secret");
		if (entry == options.end()) {
			return false;
		}
		result = entry->second;
		return true;
	}
};

//! What the engine knows about a file before it is opened
struct OpenFileInfo {
	OpenFileInfo() = default;
	OpenFileInfo(string path_p) : path(std::move(path_p)) { // NOLINT: allow implicit conversion
	}
	OpenFileInfo(const char *path_p) : path(path_p) { // NOLINT: allow implicit conversion
	}
	string path;
	shared_ptr<ExtendedOpenFileInfo> extended_info;
};

struct FileOpenerInfo {
	FileOpenerInfo() = default;
	FileOpenerInfo(OpenFileInfo file_p) : file(std::move(file_p)) { // NOLINT: allow implicit conversion
	}
	OpenFileInfo file;
};

//! The way the extension reaches settings and secrets of the client that performs an operation
class FileOpener {
public:
	explicit FileOpener(cxx::Context &context_p) : context(context_p) {
	}

private:
	shared_ptr<Logger> logger;

public:
	cxx::Context &context;

public:
	//! A logger that follows the logging settings the client has now
	shared_ptr<Logger> GetLogger() {
		if (!logger) {
			logger = Logger::Create(context);
		}
		return logger;
	}

	static optional_ptr<cxx::Context> TryGetContext(optional_ptr<FileOpener> opener) {
		if (!opener) {
			return nullptr;
		}
		return &opener->context;
	}

	//! Reads a setting; false when it does not exist or is NULL
	template <class T>
	static bool TryGetCurrentSetting(optional_ptr<FileOpener> opener, const char *name, T &result,
	                                 optional_ptr<FileOpenerInfo> = nullptr) {
		if (!opener) {
			return false;
		}
		return TryGetSetting(opener->context, name, result);
	}

	template <class T>
	static bool TryGetSetting(cxx::Context &context, const char *name, T &result) {
		auto option = context.GetConfig().TryGetOption(name);
		if (!option || option->value.IsNull()) {
			return false;
		}
		ReadValue(option->value, result);
		return true;
	}

	static void ReadValue(const cxx::Value &value, bool &result) {
		result = value.Get<bool>();
	}
	static void ReadValue(const cxx::Value &value, uint64_t &result) {
		result = value.Get<uint64_t>();
	}
	static void ReadValue(const cxx::Value &value, int64_t &result) {
		result = value.Get<int64_t>();
	}
	static void ReadValue(const cxx::Value &value, float &result) {
		result = value.Get<float>();
	}
	static void ReadValue(const cxx::Value &value, double &result) {
		result = value.Get<double>();
	}
	static void ReadValue(const cxx::Value &value, string &result) {
		auto text = value.Get<cxx::varchar_t>();
		result.assign(text.data(), text.size());
	}
};

//! The opener of the operation the current thread runs, if the operation has a context. Reads and writes run
//! without one, so what needs a context (refreshing credentials) only works inside the operations that have it.
class ActiveOpener {
public:
	static FileOpener *Get() {
		return Slot();
	}

	class Scope {
	public:
		explicit Scope(FileOpener &opener) : previous(Slot()) {
			Slot() = &opener;
		}
		~Scope() {
			Slot() = previous;
		}
		Scope(const Scope &) = delete;
		Scope &operator=(const Scope &) = delete;

	private:
		FileOpener *previous;
	};

private:
	static FileOpener *&Slot() {
		static thread_local FileOpener *slot = nullptr;
		return slot;
	}
};

//! Whether the configuration lets the operation the current thread runs reach a path of its own accord, for the
//! operations that have no context of a client to ask
class ActiveAccessCheck {
public:
	using Check = std::function<bool(const string &)>;

	static const Check *Get() {
		return Slot();
	}

	class Scope {
	public:
		explicit Scope(const Check &check) : previous(Slot()) {
			Slot() = &check;
		}
		~Scope() {
			Slot() = previous;
		}
		Scope(const Scope &) = delete;
		Scope &operator=(const Scope &) = delete;

	private:
		const Check *previous;
	};

private:
	static const Check *&Slot() {
		static thread_local const Check *slot = nullptr;
		return slot;
	}
};

} // namespace httpfs_stable
} // namespace duckdb
