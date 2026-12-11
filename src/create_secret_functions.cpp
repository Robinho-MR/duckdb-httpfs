#include "compat/compat.hpp"
#include "create_secret_functions.hpp"
#include "s3/s3_provider.hpp"
#include "s3/s3fs.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! Reads what the statement gave to the secret function
static CreateSecretInput ReadCreateInput(cxx::SecretFunction::CreateInput &create_input) {
	auto &statement = create_input.GetInput();
	CreateSecretInput result;
	result.type = statement.GetType();
	result.provider = statement.GetProvider();
	result.name = statement.GetName();
	result.scope = statement.GetScopes();
	for (auto &key : statement.GetKeys()) {
		auto value = statement.GetValue(key);
		if (value) {
			result.options[StringUtil::Lower(key)] = Value::FromCxx(*value);
		}
	}
	return result;
}

static bool IsTrue(const Value &value) {
	return StringUtil::Lower(value.ToString()) == "true";
}

static bool MapContainsKey(const Value &map, const string &name) {
	for (const auto &entry : map.MapEntries()) {
		if (StringUtil::CIEquals(entry.first, name)) {
			return true;
		}
	}
	return false;
}

struct S3SecretBuilder {
public:
	explicit S3SecretBuilder(CreateSecretInput &input_p) : input(input_p) {
		auto scope = input.scope.empty() ? S3SecretConfig::DefaultSecretScope(input.type) : input.scope;
		secret = make_uniq<KeyValueSecret>(std::move(scope), input.type, input.provider, input.name);
		secret->redact_keys = {"secret", "session_token"};
	}

public:
	unique_ptr<KeyValueSecret> Create() {
		S3SecretConfig::ApplySecretDefaults(input, *secret);
		for (const auto &option : input.options) {
			ApplyOption(StringUtil::Lower(option.first), option.second);
		}
		return std::move(secret);
	}

private:
	void ApplyOption(const string &name, const Value &value) {
		if (name == "key_id" || name == "secret" || name == "http_proxy" || name == "http_proxy_password" ||
		    name == "http_proxy_username" || name == "extra_http_headers") {
			secret->secret_map[name] = value;
		} else if (name == "region" || name == "session_token" || name == "endpoint" || name == "kms_key_id") {
			secret->secret_map[name] = Value(value.ToString());
		} else if (name == "url_style") {
			auto url_style = StringUtil::Lower(value.ToString());
			S3AuthURLParams::ParseStyle(url_style);
			secret->secret_map[name] = Value(url_style);
		} else if (name == "use_ssl" || name == "verify_ssl" || name == "url_compatibility_mode" ||
		           name == "requester_pays") {
			SetBooleanOption(name, value);
		} else if (name == "refresh") {
			SetRefresh(value);
		} else if (name == "refresh_info") {
			SetRefreshInfo(value);
		} else if (S3SecretConfig::TryApplySecretOption(input, name, value, *secret)) {
			return;
		} else {
			throw InvalidInputException("Unknown named parameter passed to CreateSecretFunctionInternal: " + name);
		}
	}

	void SetBooleanOption(const string &name, const Value &value) {
		auto text = StringUtil::Lower(value.ToString());
		if (!value.IsBool() && text != "true" && text != "false") {
			throw InvalidInputException("Invalid type passed to secret option: '%s', expected: 'BOOLEAN'", name);
		}
		secret->secret_map[name] = Value(IsTrue(value));
	}

	void SetRefresh(const Value &value) {
		if (refresh) {
			throw InvalidInputException("Can not set `refresh` and `refresh_info` at the same time");
		}
		refresh = StringUtil::Lower(value.ToString()) == "auto";
		secret->secret_map["refresh"] = Value("auto");
		vector<std::pair<string, string>> entries;
		for (const auto &option : input.options) {
			// the options that are maps cannot be kept as text and are not refreshed
			if (option.second.IsMap()) {
				continue;
			}
			entries.emplace_back(StringUtil::Lower(option.first), option.second.ToString());
			if (StringUtil::CIEquals(option.first, "sse_c_key")) {
				secret->redact_keys.insert("refresh_info");
			}
		}
		secret->secret_map["refresh_info"] = Value::Map(std::move(entries));
	}

	void SetRefreshInfo(const Value &value) {
		if (refresh) {
			throw InvalidInputException("Can not set `refresh` and `refresh_info` at the same time");
		}
		refresh = true;
		if (MapContainsKey(value, "sse_c_key")) {
			secret->redact_keys.insert("refresh_info");
		}
		secret->secret_map["refresh_info"] = value;
	}

private:
	CreateSecretInput &input;
	unique_ptr<KeyValueSecret> secret;
	bool refresh = false;
};

void CreateS3SecretFunctions::Register(cxx::Extension &extension, cxx::Factory &factory) {
	for (const auto secret_type : S3SecretConfig::SecretTypes()) {
		RegisterCreateSecretFunction(extension, factory, secret_type);
	}
}

void CreateS3SecretFunctions::CreateS3SecretFromConfig(cxx::SecretFunction::CreateInput &create_input) {
	auto input = ReadCreateInput(create_input);
	auto secret = S3SecretBuilder(input).Create();
	secret->WriteTo(create_input.GetOutput(), create_input.GetContext().GetFactory());
}

static bool CredentialMaterialChanged(const cxx::Secret &old_secret, const KeyValueSecret &new_secret) {
	for (const auto key : S3SecretConfig::CredentialMaterialKeys()) {
		auto old_value = old_secret.GetValue(key);
		auto entry = new_secret.secret_map.find(key);
		auto new_has_value = entry != new_secret.secret_map.end();
		if (old_value.has_value() != new_has_value) {
			return true;
		}
		if (old_value && Value::FromCxx(*old_value).ToString() != entry->second.ToString()) {
			return true;
		}
	}
	return false;
}

bool CreateS3SecretFunctions::TryRefreshS3Secret(cxx::Context &context, const cxx::Secret &secret_to_refresh) {
	auto refresh_value = secret_to_refresh.GetValue("refresh_info");
	if (!refresh_value) {
		return false;
	}
	auto refresh_info = Value::FromCxx(*refresh_value);

	CreateSecretInput input;
	input.type = secret_to_refresh.GetType();
	input.provider = secret_to_refresh.GetProvider();
	input.name = secret_to_refresh.GetName();
	input.scope = secret_to_refresh.GetScopes();
	for (const auto &entry : refresh_info.MapEntries()) {
		input.options[StringUtil::Lower(entry.first)] = Value(entry.second);
	}

	try {
		auto built = S3SecretBuilder(input).Create();
		auto &factory = context.GetFactory();
		auto output = cxx::Secret::Create(factory);
		output.SetType(input.type).SetProvider(input.provider).SetName(input.name);
		output.SetStorage(secret_to_refresh.GetStorage()).SetPersistType(secret_to_refresh.GetPersistType());
		// the engine runs the create function with the refresh options, as for any secret
		output.ClearScopes();
		for (auto &scope : input.scope) {
			output.AddScope(scope);
		}
		for (auto &option : input.options) {
			output.SetValue(option.first, option.second.ToCxx(factory));
		}
		context.CreateSecret(output, cxx::SecretOnConflict::REPLACE);
		if (CredentialMaterialChanged(secret_to_refresh, *built)) {
			auto entry = built->secret_map.find("key_id");
			auto key_id = entry == built->secret_map.end() ? Value() : entry->second;
			context.Log(cxx::LogLevel::LOG_INFO,
			            StringUtil::Format("Successfully refreshed secret: \"%s\", new key_id: %s",
			                               secret_to_refresh.GetName(), key_id.ToString()));
		}
		return true;
	} catch (std::exception &ex) {
		throw InvalidInputException("Exception thrown while trying to refresh secret \"%s\". To fix this, please "
		                            "recreate or remove the secret and try again. Error: '%s'",
		                            secret_to_refresh.GetName(), ex.what());
	}
}

static void AddNamedParameters(cxx::SecretFunction &function, cxx::Factory &factory,
                               const vector<std::pair<string, string>> &parameters) {
	for (auto &parameter : parameters) {
		function.AddNamedParameter(parameter.first, factory.ParseType(parameter.second));
	}
}

void CreateS3SecretFunctions::RegisterCreateSecretFunction(cxx::Extension &extension, cxx::Factory &factory,
                                                           const string &type) {
	auto function = cxx::SecretFunction::Create(factory);
	function.SetType(type).SetProvider("config").SetDefault().SetCreateCallback(CreateS3SecretFromConfig);
	AddNamedParameters(function, factory,
	                   {{"key_id", "VARCHAR"},
	                    {"secret", "VARCHAR"},
	                    {"region", "VARCHAR"},
	                    {"session_token", "VARCHAR"},
	                    {"endpoint", "VARCHAR"},
	                    {"url_style", "VARCHAR"},
	                    {"use_ssl", "BOOLEAN"},
	                    {"verify_ssl", "BOOLEAN"},
	                    {"kms_key_id", "VARCHAR"},
	                    {"url_compatibility_mode", "BOOLEAN"},
	                    {"requester_pays", "BOOLEAN"},
	                    // Whether a secret refresh attempt should be made when the secret appears to be incorrect
	                    {"refresh", "VARCHAR"},
	                    // Params for HTTP configuration
	                    {"http_proxy", "VARCHAR"},
	                    {"http_proxy_password", "VARCHAR"},
	                    {"http_proxy_username", "VARCHAR"},
	                    {"extra_http_headers", "MAP(VARCHAR, VARCHAR)"},
	                    // Debugging/testing option: how the secret will be refreshed, as a manually specified MAP
	                    {"refresh_info", "MAP(VARCHAR, VARCHAR)"}});
	AddNamedParameters(function, factory, S3SecretConfig::ExtraNamedParameters(type));
	extension.Register(function);
}

void CreateBearerTokenFunctions::Register(cxx::Extension &extension, cxx::Factory &factory) {
	// Huggingface config provider
	auto config_function = cxx::SecretFunction::Create(factory);
	config_function.SetType(HUGGINGFACE_TYPE)
	    .SetProvider("config")
	    .SetDefault()
	    .SetCreateCallback(CreateBearerSecretFromConfig);
	AddNamedParameters(config_function, factory, {{"token", "VARCHAR"}});
	extension.Register(config_function);

	// Huggingface credential_chain provider
	auto chain_function = cxx::SecretFunction::Create(factory);
	chain_function.SetType(HUGGINGFACE_TYPE)
	    .SetProvider("credential_chain")
	    .SetCreateCallback(CreateHuggingFaceSecretFromCredentialChain);
	extension.Register(chain_function);
}

static void CreateBearerSecret(cxx::SecretFunction::CreateInput &create_input, const string &token) {
	auto input = ReadCreateInput(create_input);
	// Set scope to user provided scope or the default
	auto scope = input.scope;
	if (scope.empty()) {
		if (input.type == CreateBearerTokenFunctions::HUGGINGFACE_TYPE) {
			scope.push_back("hf://");
		} else {
			throw InternalException("Unknown secret type found in httpfs extension: '%s'", input.type);
		}
	}
	KeyValueSecret secret(scope, input.type, input.provider, input.name);
	secret.secret_map["token"] = Value(token);
	secret.redact_keys = {"token"};
	secret.WriteTo(create_input.GetOutput(), create_input.GetContext().GetFactory());
}

void CreateBearerTokenFunctions::CreateBearerSecretFromConfig(cxx::SecretFunction::CreateInput &create_input) {
	string token;
	auto input = ReadCreateInput(create_input);
	auto entry = input.options.find("token");
	if (entry != input.options.end()) {
		token = entry->second.ToString();
	}
	CreateBearerSecret(create_input, token);
}

static string ReadTokenFileContents(cxx::Context &context, const string &token_path) {
	// use the file system of the client, which enforces the file access settings (enable_external_access etc.)
	auto fs = context.GetFileSystem();
	auto handle = fs.OpenFile(token_path, {cxx::FileFlags::READ});
	string content;
	char buffer[1024];
	while (true) {
		auto read = handle.Read(buffer, sizeof(buffer));
		if (read == 0) {
			break;
		}
		content.append(buffer, read);
		if (content.find('\n') != string::npos) {
			break;
		}
	}
	auto newline = content.find('\n');
	if (newline != string::npos) {
		content.resize(newline);
	}
	if (!content.empty() && content.back() == '\r') {
		content.pop_back();
	}
	return content;
}

static string ReadTokenFile(cxx::Context &context, const string &token_path, const string &error_source_message) {
	try {
		return ReadTokenFileContents(context, token_path);
	} catch (std::exception &ex) {
		throw IOException("Failed to read token path '%s'%s. (error: %s)", token_path, error_source_message, ex.what());
	}
}

static string TryReadTokenFile(cxx::Context &context, const string &token_path) {
	try {
		return ReadTokenFileContents(context, token_path);
	} catch (std::exception &) {
		return "";
	}
}

void CreateBearerTokenFunctions::CreateHuggingFaceSecretFromCredentialChain(
    cxx::SecretFunction::CreateInput &create_input) {
	auto &context = create_input.GetContext();
	// Step 1: Try the ENV variable HF_TOKEN
	const char *hf_token_env = std::getenv("HF_TOKEN");
	if (hf_token_env) {
		return CreateBearerSecret(create_input, hf_token_env);
	}
	// Step 2: Try the ENV variable HF_TOKEN_PATH
	const char *hf_token_path_env = std::getenv("HF_TOKEN_PATH");
	if (hf_token_path_env) {
		auto token = ReadTokenFile(context, hf_token_path_env, " fetched from HF_TOKEN_PATH env variable");
		return CreateBearerSecret(create_input, token);
	}

	// Step 3: Try the path $HF_HOME/token
	const char *hf_home_env = std::getenv("HF_HOME");
	if (hf_home_env) {
		auto token_path = string(hf_home_env) + "/token";
		auto token = ReadTokenFile(context, token_path, " constructed using the HF_HOME variable: '$HF_HOME/token'");
		return CreateBearerSecret(create_input, token);
	}

	// Step 4: Check the default path
	auto token = TryReadTokenFile(context, "~/.cache/huggingface/token");
	CreateBearerSecret(create_input, token);
}

} // namespace httpfs_stable
} // namespace duckdb
