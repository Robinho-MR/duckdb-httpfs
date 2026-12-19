#pragma once

#include "compat/common.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! Declares the options of the extension, with the values they have until they are set
class OptionRegistrar {
public:
	using Callback = cxx::CustomOption::UpdateCallback;

	OptionRegistrar(cxx::Extension &extension_p, cxx::Factory &factory_p) : extension(extension_p), factory(factory_p) {
	}

	cxx::Factory &GetFactory() {
		return factory;
	}

	//! The next option declared is superseded by a secret key
	OptionRegistrar &Deprecated() {
		next_deprecated = true;
		return *this;
	}
	//! The next option declared is for debugging only
	OptionRegistrar &Debug() {
		next_debug = true;
		return *this;
	}

	void Boolean(const char *name, const char *description, bool default_value, Callback callback = nullptr,
	             cxx::SettingScope scope = cxx::SettingScope::DEFAULT) {
		auto option = Start(name, description, "BOOLEAN");
		option.SetDefaultValue(cxx::Value::Create(factory, default_value));
		Finish(option, callback, scope);
	}
	//! A BOOLEAN option that reads as NULL until it is set
	void NullableBoolean(const char *name, const char *description, Callback callback, cxx::SettingScope scope) {
		auto option = Start(name, description, "BOOLEAN");
		Finish(option, callback, scope);
	}
	void UBigInt(const char *name, const char *description, uint64_t default_value, Callback callback = nullptr,
	             cxx::SettingScope scope = cxx::SettingScope::DEFAULT) {
		auto option = Start(name, description, "UBIGINT");
		option.SetDefaultValue(cxx::Value::Create(factory, default_value));
		Finish(option, callback, scope);
	}
	void Float(const char *name, const char *description, float default_value) {
		auto option = Start(name, description, "FLOAT");
		option.SetDefaultValue(cxx::Value::Create(factory, default_value));
		Finish(option, nullptr, cxx::SettingScope::DEFAULT);
	}
	//! A VARCHAR option; without a default it reads as NULL until it is set
	void Varchar(const char *name, const char *description, const char *default_value = nullptr,
	             Callback callback = nullptr, cxx::SettingScope scope = cxx::SettingScope::DEFAULT) {
		auto option = Start(name, description, "VARCHAR");
		if (default_value) {
			option.SetDefaultValue(cxx::Value::Create(factory, cxx::varchar_t(default_value)));
		}
		Finish(option, callback, scope);
	}
	void HeaderMap(const char *name, const char *description, Callback callback) {
		auto option = Start(name, description, "MAP(VARCHAR, VARCHAR)");
		option.SetDefaultValue(
		    cxx::Value::CreateMap(factory, factory.ParseType("VARCHAR"), factory.ParseType("VARCHAR")));
		Finish(option, callback, cxx::SettingScope::GLOBAL);
	}
	void VarcharList(const char *name, const char *description, Callback callback, cxx::SettingScope scope) {
		auto option = Start(name, description, "VARCHAR[]");
		option.SetDefaultValue(cxx::Value::CreateList(factory, factory.ParseType("VARCHAR")));
		Finish(option, callback, scope);
	}

private:
	cxx::CustomOption Start(const char *name, const char *description, const char *type) {
		auto option = cxx::CustomOption::Create(factory);
		option.SetName(name).SetType(factory.ParseType(type)).SetDescription(description);
		return option;
	}

	void Finish(cxx::CustomOption &option, Callback callback, cxx::SettingScope scope) {
		if (callback) {
			option.SetUpdateCallback(callback);
		}
		option.SetDeprecated(next_deprecated).SetDebug(next_debug);
		next_deprecated = false;
		next_debug = false;
		if (scope == cxx::SettingScope::GLOBAL) {
			option.SetSupportsScope(cxx::SettingScope::SESSION, false);
			option.SetDefaultScope(cxx::SettingScope::GLOBAL);
		}
		extension.Register(option);
	}

	cxx::Extension &extension;
	cxx::Factory &factory;
	bool next_deprecated = false;
	bool next_debug = false;
};

} // namespace httpfs_stable
} // namespace duckdb
