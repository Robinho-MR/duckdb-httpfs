#include "compat/secrets.hpp"

namespace duckdb {
inline namespace httpfs_stable {

Value Value::FromCxx(const cxx::Value &value) {
	Value result;
	if (value.IsNull()) {
		return result;
	}
	auto id = value.GetLogicalType().GetTypeId();
	if (id == cxx::LogicalTypeId::MAP) {
		result.kind = Kind::MAP;
		for (idx_t i = 0; i + 1 < value.GetChildCount(); i += 2) {
			auto key = value.GetChild(i);
			auto entry = value.GetChild(i + 1);
			if (entry.IsNull()) {
				result.null_map_keys.push_back(key.ToText());
			}
			result.map_entries.emplace_back(key.ToText(), entry.IsNull() ? string() : entry.ToText());
		}
		return result;
	}
	if (id == cxx::LogicalTypeId::VARCHAR) {
		result.kind = Kind::TEXT;
		auto text = value.Get<cxx::varchar_t>();
		result.text.assign(text.data(), text.size());
		return result;
	}
	result.kind = id == cxx::LogicalTypeId::BOOLEAN ? Kind::BOOL : Kind::TEXT;
	result.text = value.ToText();
	return result;
}

cxx::Value Value::ToCxx(cxx::Factory &factory) const {
	auto varchar = factory.ParseType("VARCHAR");
	switch (kind) {
	case Kind::NUL:
		return cxx::Value::CreateNull(factory, varchar);
	case Kind::BOOL:
		return cxx::Value::Create(factory, GetValue<bool>());
	case Kind::MAP: {
		if (map_entries.empty()) {
			return cxx::Value::CreateMap(factory, varchar, varchar);
		}
		vector<std::pair<cxx::Value, cxx::Value>> entries;
		for (auto &entry : map_entries) {
			entries.emplace_back(cxx::Value::Create(factory, cxx::varchar_t(entry.first.c_str())),
			                     cxx::Value::Create(factory, cxx::varchar_t(entry.second.c_str())));
		}
		return cxx::Value::CreateMap(factory, entries);
	}
	default:
		return cxx::Value::Create(factory, cxx::varchar_t(text.c_str()));
	}
}

void KeyValueSecret::WriteTo(cxx::Secret &output, cxx::Factory &factory) const {
	output.ClearScopes();
	for (auto &entry : scope) {
		output.AddScope(entry);
	}
	for (auto &entry : secret_map) {
		output.SetValue(entry.first, entry.second.ToCxx(factory));
	}
	for (auto &key : redact_keys) {
		output.AddRedactedKey(key);
	}
}

KeyValueSecretReader::KeyValueSecretReader(FileOpener &opener_p, optional_ptr<FileOpenerInfo> info,
                                           const char **secret_types, idx_t secret_types_len)
    : opener(opener_p) {
	Lookup(info, secret_types, secret_types_len);
}

KeyValueSecretReader::KeyValueSecretReader(FileOpener &opener_p, optional_ptr<FileOpenerInfo> info,
                                           const char *secret_type)
    : opener(opener_p) {
	const char *types[] = {secret_type};
	Lookup(info, types, 1);
}

//! Length of the longest scope of the secret that is a prefix of the path; 0 for a secret without scopes
idx_t SecretScopeScore(const cxx::Secret &secret, const string &path) {
	idx_t best = 0;
	for (auto &scope : secret.GetScopes()) {
		if (StringUtil::StartsWith(path, scope)) {
			best = MaxValue<idx_t>(best, scope.size() + 1);
		}
	}
	return best;
}

void KeyValueSecretReader::Lookup(optional_ptr<FileOpenerInfo> info, const char **secret_types,
                                  idx_t secret_types_len) {
	if (!info) {
		return;
	}
	auto &context = opener.context;
	string secret_name;
	if (info->file.extended_info && info->file.extended_info->TryGetSecretName(secret_name)) {
		auto named = context.GetSecretByName(secret_name);
		if (!named) {
			throw InvalidInputException("Secret with name \"%s\" not found", secret_name);
		}
		secret = make_shared_ptr<cxx::Secret>(std::move(*named));
		return;
	}
	idx_t best_score = 0;
	for (idx_t i = 0; i < secret_types_len; i++) {
		auto match = context.LookupSecret(info->file.path, secret_types[i]);
		if (!match) {
			continue;
		}
		auto score = SecretScopeScore(*match, info->file.path) + 1;
		if (score > best_score) {
			best_score = score;
			secret = make_shared_ptr<cxx::Secret>(std::move(*match));
		}
	}
}

SettingLookupResult KeyValueSecretReader::TryGetSecretKey(const string &key, Value &result) const {
	if (!secret) {
		return SettingLookupResult();
	}
	auto value = secret->GetValue(key);
	if (!value) {
		return SettingLookupResult();
	}
	result = Value::FromCxx(*value);
	return SettingLookupResult(SettingScope::SECRET);
}

SettingLookupResult KeyValueSecretReader::TryGetSecretKeyOrSetting(const string &secret_key, const string &setting_name,
                                                                   Value &result) const {
	auto lookup = TryGetSecretKey(secret_key, result);
	if (lookup) {
		return lookup;
	}
	auto option = opener.context.GetConfig().TryGetOption(setting_name);
	if (!option) {
		return SettingLookupResult();
	}
	result = Value::FromCxx(option->value);
	return SettingLookupResult(option->scope == cxx::SettingScope::GLOBAL ? SettingScope::GLOBAL : SettingScope::LOCAL);
}

} // namespace httpfs_stable
} // namespace duckdb
