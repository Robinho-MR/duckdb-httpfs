#pragma once

#include "compat/common.hpp"
#include "compat/exception.hpp"
#include "compat/file_opener.hpp"
#include "compat/string_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

using Identifier = string;

//! A loosely typed value read from a secret or a setting. Maps are kept as their key/value text pairs.
class Value {
public:
	enum class Kind : uint8_t { NUL, TEXT, BOOL, MAP };

	Value() = default;
	explicit Value(const string &text_p) : kind(Kind::TEXT), text(text_p) {
	}
	explicit Value(const char *text_p) : kind(Kind::TEXT), text(text_p) {
	}
	explicit Value(bool b) : kind(Kind::BOOL), text(b ? "true" : "false") {
	}
	explicit Value(int64_t v) : kind(Kind::TEXT), text(std::to_string(v)) {
	}
	explicit Value(uint64_t v) : kind(Kind::TEXT), text(std::to_string(v)) {
	}

	static Value Map(vector<std::pair<string, string>> entries) {
		Value result;
		result.kind = Kind::MAP;
		result.map_entries = std::move(entries);
		return result;
	}
	static Value FromCxx(const cxx::Value &value);
	//! The value as a typed engine value: VARCHAR, BOOLEAN or MAP(VARCHAR, VARCHAR)
	cxx::Value ToCxx(cxx::Factory &factory) const;

	bool IsNull() const {
		return kind == Kind::NUL;
	}
	bool IsMap() const {
		return kind == Kind::MAP;
	}
	bool IsBool() const {
		return kind == Kind::BOOL;
	}
	const vector<std::pair<string, string>> &MapEntries() const {
		return map_entries;
	}
	//! The keys of a map whose value is NULL (their entry holds the empty string)
	const vector<string> &NullMapKeys() const {
		return null_map_keys;
	}
	//! The value as text; NULL is the empty string
	string ToString() const {
		return text;
	}

	template <class T>
	T GetValue() const;

private:
	Kind kind = Kind::NUL;
	string text;
	vector<std::pair<string, string>> map_entries;
	vector<string> null_map_keys;
};

template <>
inline string Value::GetValue<string>() const {
	return text;
}
template <>
inline bool Value::GetValue<bool>() const {
	auto lower = StringUtil::Lower(text);
	return lower == "true" || lower == "1" || lower == "t" || lower == "yes";
}
template <>
inline int64_t Value::GetValue<int64_t>() const {
	return std::stoll(text);
}
template <>
inline uint64_t Value::GetValue<uint64_t>() const {
	return std::stoull(text);
}
template <>
inline double Value::GetValue<double>() const {
	return std::stod(text);
}

enum class SettingScope : uint8_t { LOCAL, GLOBAL, SECRET, INVALID };

//! Where a lookup found its value, if it did
class SettingLookupResult {
public:
	SettingLookupResult() : scope(SettingScope::INVALID) {
	}
	explicit SettingLookupResult(SettingScope scope_p) : scope(scope_p) {
	}
	explicit operator bool() const {
		return scope != SettingScope::INVALID;
	}
	SettingScope GetScope() const {
		return scope;
	}

private:
	SettingScope scope;
};

//! Reads keys of the secret that applies to a path, falling back to settings
class KeyValueSecretReader {
public:
	KeyValueSecretReader(FileOpener &opener, optional_ptr<FileOpenerInfo> info, const char **secret_types,
	                     idx_t secret_types_len);
	KeyValueSecretReader(FileOpener &opener, optional_ptr<FileOpenerInfo> info, const char *secret_type);

public:
	SettingLookupResult TryGetSecretKey(const string &key, Value &result) const;

	template <class T>
	SettingLookupResult TryGetSecretKey(const string &key, T &result) const {
		Value value;
		auto lookup = TryGetSecretKey(key, value);
		if (lookup && !value.IsNull()) {
			result = value.GetValue<T>();
		}
		return lookup;
	}

	SettingLookupResult TryGetSecretKeyOrSetting(const string &secret_key, const string &setting_name,
	                                             Value &result) const;

	template <class T>
	SettingLookupResult TryGetSecretKeyOrSetting(const string &secret_key, const string &setting_name,
	                                             T &result) const {
		Value value;
		auto lookup = TryGetSecretKeyOrSetting(secret_key, setting_name, value);
		if (lookup && !value.IsNull()) {
			result = value.GetValue<T>();
		}
		return lookup;
	}

	//! Whether a secret was found
	bool HasSecret() const {
		return secret != nullptr;
	}

private:
	void Lookup(optional_ptr<FileOpenerInfo> info, const char **secret_types, idx_t secret_types_len);

	FileOpener &opener;
	shared_ptr<cxx::Secret> secret;
};

//! How well the scopes of a secret match a path: the length of the longest matching scope plus one, 0 for none
idx_t SecretScopeScore(const cxx::Secret &secret, const string &path);

//! What a CREATE SECRET statement gave to a secret function
struct CreateSecretInput {
	string type;
	string provider;
	string name;
	vector<string> scope;
	//! The options of the statement, by lower case name
	std::map<string, Value> options;
};

//! The secret a secret function builds before it is handed to the engine
class KeyValueSecret {
public:
	KeyValueSecret(vector<string> scope_p, string type_p, string provider_p, string name_p)
	    : scope(std::move(scope_p)), type(std::move(type_p)), provider(std::move(provider_p)), name(std::move(name_p)) {
	}

	vector<string> scope;
	string type;
	string provider;
	string name;
	std::map<string, Value> secret_map;
	set<string> redact_keys;

	//! Copies the keys, scope and redaction into an engine secret
	void WriteTo(cxx::Secret &output, cxx::Factory &factory) const;
};

} // namespace httpfs_stable
} // namespace duckdb
