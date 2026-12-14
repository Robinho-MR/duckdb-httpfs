#include "compat/compat.hpp"
#include "s3/s3_settings.hpp"

#include "compat/options.hpp"
#include "s3/s3_auth.hpp"

namespace duckdb {
inline namespace httpfs_stable {

namespace {

//! The state of s3_enable_deprecated_url_parameters. NULL and true are reversible; only an explicit false locks it.
enum class URLParametersState : uint8_t { DEFAULT, ENABLED, DISABLED };
std::atomic<uint8_t> url_parameters_state {static_cast<uint8_t>(URLParametersState::DEFAULT)};

constexpr const char *URL_PARAMETERS_OPTION = "s3_enable_deprecated_url_parameters";
constexpr uint64_t BLOCK_SIZE = 262144;

//! Parses a memory size such as "80GB" or "512MiB" to bytes
idx_t ParseMemoryLimit(const string &input) {
	string text = input;
	StringUtil::Trim(text);
	idx_t position = 0;
	while (position < text.size() &&
	       (std::isdigit(static_cast<unsigned char>(text[position])) || text[position] == '.')) {
		position++;
	}
	if (position == 0) {
		throw InvalidInputException("Unable to parse memory size \"%s\"", input);
	}
	double number = std::stod(text.substr(0, position));
	auto unit = StringUtil::Lower(text.substr(position));
	StringUtil::Trim(unit);
	double multiplier = 1;
	if (unit.empty() || unit == "b" || unit == "byte" || unit == "bytes") {
		multiplier = 1;
	} else if (unit == "kb" || unit == "k") {
		multiplier = 1000.0;
	} else if (unit == "mb" || unit == "m") {
		multiplier = 1000.0 * 1000.0;
	} else if (unit == "gb" || unit == "g") {
		multiplier = 1000.0 * 1000.0 * 1000.0;
	} else if (unit == "tb" || unit == "t") {
		multiplier = 1000.0 * 1000.0 * 1000.0 * 1000.0;
	} else if (unit == "kib") {
		multiplier = 1024.0;
	} else if (unit == "mib") {
		multiplier = 1024.0 * 1024.0;
	} else if (unit == "gib") {
		multiplier = 1024.0 * 1024.0 * 1024.0;
	} else if (unit == "tib") {
		multiplier = 1024.0 * 1024.0 * 1024.0 * 1024.0;
	} else {
		throw InvalidInputException("Unknown unit for memory size \"%s\"", input);
	}
	return static_cast<idx_t>(number * multiplier);
}

struct S3UploadSizing {
	static bool ScheduleCovers(uint64_t initial_part_size, uint64_t max_file_size, idx_t max_parts,
	                           idx_t growth_interval, idx_t maximum_part_size) {
		uint64_t capacity = 0;
		idx_t completed_parts = 0;
		while (completed_parts < max_parts) {
			auto part_size = PartSize(initial_part_size, growth_interval, completed_parts, maximum_part_size);
			auto parts_at_size = MinValue<idx_t>(growth_interval, max_parts - completed_parts);
			if (part_size > (max_file_size - MinValue<uint64_t>(capacity, max_file_size)) / parts_at_size) {
				return true;
			}
			capacity += part_size * parts_at_size;
			if (capacity >= max_file_size) {
				return true;
			}
			completed_parts += parts_at_size;
		}
		return false;
	}

	static idx_t PartSize(uint64_t initial_part_size, idx_t growth_interval, idx_t completed_parts,
	                      idx_t maximum_part_size) {
		auto result = initial_part_size;
		auto doubling_count = completed_parts / growth_interval;
		while (doubling_count > 0 && result < maximum_part_size) {
			result = result > maximum_part_size / 2 ? maximum_part_size : result * 2;
			doubling_count--;
		}
		return NumericCast<idx_t>(result);
	}

	static idx_t InitialPartSize(uint64_t max_file_size, idx_t max_parts, idx_t growth_interval,
	                             const S3MultipartUploadPolicy &policy) {
		const auto block_size = BLOCK_SIZE;
		D_ASSERT(policy.minimum_part_size % block_size == 0);
		D_ASSERT(policy.maximum_part_size % block_size == 0);
		auto lower = NumericCast<uint64_t>(policy.minimum_part_size) / block_size;
		auto upper = NumericCast<uint64_t>(policy.maximum_part_size) / block_size;
		while (lower < upper) {
			auto middle = lower + (upper - lower) / 2;
			if (ScheduleCovers(middle * block_size, max_file_size, max_parts, growth_interval,
			                   policy.maximum_part_size)) {
				upper = middle;
			} else {
				lower = middle + 1;
			}
		}
		return NumericCast<idx_t>(lower * block_size);
	}

	static idx_t FixedPartSize(uint64_t required_part_size, const S3MultipartUploadPolicy &policy) {
		auto part_size = NumericCast<uint64_t>(policy.minimum_part_size);
		while (part_size < required_part_size && part_size <= policy.maximum_part_size / 2) {
			part_size *= 2;
		}
		if (part_size >= required_part_size) {
			return NumericCast<idx_t>(part_size);
		}
		D_ASSERT(required_part_size <= policy.maximum_part_size);
		return policy.maximum_part_size;
	}
};

static void ValidateMultipartUploadPolicy(const S3MultipartUploadPolicy &policy) {
	if (policy.minimum_part_size == 0) {
		throw InvalidConfigurationException("S3 multipart upload policy requires a nonzero minimum part size");
	}
	if (policy.maximum_part_size < policy.minimum_part_size) {
		throw InvalidConfigurationException(
		    "S3 multipart upload policy maximum part size is smaller than its minimum part size");
	}
	if (policy.maximum_part_count == 0) {
		throw InvalidConfigurationException("S3 multipart upload policy requires a nonzero maximum part count");
	}
	if (policy.maximum_object_size.IsValid() && policy.maximum_object_size.GetIndex() == 0) {
		throw InvalidConfigurationException("S3 multipart upload policy maximum object size must be nonzero");
	}
	switch (policy.part_size_strategy) {
	case S3MultipartPartSizeStrategy::ADAPTIVE: {
		const auto block_size = BLOCK_SIZE;
		if (policy.minimum_part_size % block_size != 0 || policy.maximum_part_size % block_size != 0) {
			throw InvalidConfigurationException("Adaptive S3 multipart upload policy part sizes must be block aligned");
		}
		break;
	}
	case S3MultipartPartSizeStrategy::FIXED:
		break;
	default:
		throw InvalidConfigurationException("S3 multipart upload policy has an unknown part-size strategy");
	}
}

} // namespace

static string ReadText(const cxx::Value &value) {
	auto text = value.Get<cxx::varchar_t>();
	return string(text.data(), text.size());
}

static void SetS3URLStyle(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	if (!value.IsNull()) {
		S3AuthURLParams::ParseStyle(ReadText(value));
	}
}

static void SetURLParameters(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	const auto next = value.IsNull()      ? URLParametersState::DEFAULT
	                  : value.Get<bool>() ? URLParametersState::ENABLED
	                                      : URLParametersState::DISABLED;
	auto current = url_parameters_state.load();
	do {
		if (current == static_cast<uint8_t>(URLParametersState::DISABLED) && next != URLParametersState::DISABLED) {
			throw InvalidInputException("%s cannot be changed after being explicitly disabled", URL_PARAMETERS_OPTION);
		}
	} while (!url_parameters_state.compare_exchange_weak(current, static_cast<uint8_t>(next)));
}

static void SetURLSchemeAliases(cxx::CustomOption::UpdateInput &input) {
	if (input.GetScope() != cxx::SettingScope::GLOBAL) {
		throw InvalidInputException("s3_url_scheme_aliases can only be set globally");
	}
	auto value = input.GetValue();
	vector<string> aliases;
	if (!value.IsNull()) {
		for (idx_t i = 0; i < value.GetChildCount(); i++) {
			auto element = value.GetChild(i);
			if (element.IsNull()) {
				throw InvalidInputException("s3_url_scheme_aliases does not accept NULL elements");
			}
			aliases.push_back(ReadText(element));
		}
	}
	auto normalized = S3UrlScheme::NormalizeAliases(aliases);
	auto &factory = input.GetContext().GetFactory();
	if (normalized.empty()) {
		input.SetValue(cxx::Value::CreateList(factory, factory.ParseType("VARCHAR")));
		return;
	}
	vector<cxx::Value> values;
	for (auto &alias : normalized) {
		values.push_back(cxx::Value::Create(factory, cxx::varchar_t(alias.c_str())));
	}
	input.SetValue(cxx::Value::CreateList(factory, values));
}

static void ValidateListConcurrency(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	if (value.IsNull() || value.Get<uint64_t>() == 0) {
		throw InvalidInputException("s3_list_concurrency must be at least 1");
	}
}

S3UploadConfig S3UploadConfig::Create(uint64_t max_file_size, uint64_t max_parts,
                                      const S3MultipartUploadPolicy &policy) {
	ValidateMultipartUploadPolicy(policy);
	if (max_file_size == 0) {
		throw InvalidInputException("s3_uploader_max_filesize must be greater than zero");
	}
	if (max_parts == 0 || max_parts > policy.maximum_part_count) {
		throw InvalidInputException("s3_uploader_max_parts_per_file must be between 1 and %llu",
		                            policy.maximum_part_count);
	}
	const auto required_part_size = max_file_size / max_parts + (max_file_size % max_parts != 0);
	if (required_part_size > policy.maximum_part_size) {
		throw InvalidInputException(
		    "s3_uploader_max_filesize exceeds the size supported by s3_uploader_max_parts_per_file");
	}
	if (policy.maximum_object_size.IsValid() && max_file_size > policy.maximum_object_size.GetIndex()) {
		throw InvalidInputException("s3_uploader_max_filesize exceeds the provider's maximum object size");
	}

	S3UploadConfig result;
	result.max_file_size = max_file_size;
	result.max_parts = NumericCast<idx_t>(max_parts);
	result.maximum_part_size = policy.maximum_part_size;
	result.part_size_strategy = policy.part_size_strategy;
	if (policy.part_size_strategy == S3MultipartPartSizeStrategy::FIXED) {
		result.initial_part_size = S3UploadSizing::FixedPartSize(required_part_size, policy);
		return result;
	}
	result.growth_interval = result.max_parts / PART_SIZE_TIERS + (result.max_parts % PART_SIZE_TIERS != 0);
	result.initial_part_size =
	    S3UploadSizing::InitialPartSize(max_file_size, result.max_parts, result.growth_interval, policy);
	return result;
}

S3UploadConfig S3UploadConfig::ReadFrom(optional_ptr<FileOpener> opener, const S3MultipartUploadPolicy &policy) {
	uint64_t uploader_max_filesize = S3UploadConfig::DEFAULT_MAX_FILESIZE;
	uint64_t max_parts_per_file = S3UploadConfig::DEFAULT_MAX_PARTS_PER_FILE;
	string filesize_text;
	if (FileOpener::TryGetCurrentSetting(opener, "s3_uploader_max_filesize", filesize_text)) {
		uploader_max_filesize = ParseMemoryLimit(filesize_text);
	}
	FileOpener::TryGetCurrentSetting(opener, "s3_uploader_max_parts_per_file", max_parts_per_file);
	return Create(uploader_max_filesize, max_parts_per_file, policy);
}

idx_t S3UploadConfig::TargetPartSize(idx_t reserved_parts) const {
	if (part_size_strategy == S3MultipartPartSizeStrategy::FIXED) {
		D_ASSERT(initial_part_size <= maximum_part_size);
		return initial_part_size;
	}
	D_ASSERT(initial_part_size <= maximum_part_size);
	D_ASSERT(growth_interval > 0);
	return S3UploadSizing::PartSize(initial_part_size, growth_interval, reserved_parts, maximum_part_size);
}

idx_t S3UploadConfig::DirectPartSize(idx_t reserved_parts, idx_t remaining) const {
	auto target_part_size = TargetPartSize(reserved_parts);
	D_ASSERT(remaining >= target_part_size);
	if (part_size_strategy == S3MultipartPartSizeStrategy::FIXED) {
		return target_part_size;
	}
	return MinValue<idx_t>(remaining, maximum_part_size);
}

bool S3UploadConfig::HasPartCapacity(idx_t reserved_parts) const {
	return reserved_parts < max_parts;
}

//! The value an environment variable gives to an option, if it is set
static const char *EnvironmentValue(std::initializer_list<const char *> names) {
	const char *result = nullptr;
	for (auto name : names) {
		if (std::getenv(name)) {
			result = std::getenv(name);
		}
	}
	return result;
}

static bool EnvironmentBoolean(const char *name, bool fallback) {
	auto value = std::getenv(name);
	if (!value) {
		return fallback;
	}
	return StringUtil::Lower(value) != "false";
}

void S3Settings::Register(cxx::Extension &extension, cxx::Factory &factory) {
	OptionRegistrar options(extension, factory);
	options.Boolean(URL_PARAMETERS_OPTION,
	                "Enable deprecated S3 URL parameters. NULL disables them by default; false permanently disables "
	                "them for this database instance.",
	                false, SetURLParameters, cxx::SettingScope::GLOBAL);
	// Superseded by the matching secret keys; their defaults come from the AWS environment
	options.Deprecated().Varchar("s3_region", "S3 Region",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::DEFAULT_REGION_ENV_VAR,
	                                               AWSEnvironmentCredentialsProvider::REGION_ENV_VAR}));
	options.Deprecated().Varchar("s3_access_key_id", "S3 Access Key ID",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::ACCESS_KEY_ENV_VAR}));
	options.Deprecated().Varchar("s3_secret_access_key", "S3 Access Key",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::SECRET_KEY_ENV_VAR}));
	options.Deprecated().Varchar("s3_session_token", "S3 Session Token",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::SESSION_TOKEN_ENV_VAR}));
	options.Deprecated().Varchar("s3_endpoint", "S3 Endpoint",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::DUCKDB_ENDPOINT_ENV_VAR}));
	options.Deprecated().Varchar("s3_url_style", "S3 URL style",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::DUCKDB_URL_STYLE_ENV_VAR})
	                                 ? EnvironmentValue({AWSEnvironmentCredentialsProvider::DUCKDB_URL_STYLE_ENV_VAR})
	                                 : "vhost",
	                             SetS3URLStyle);
	options.Deprecated().Boolean("s3_use_ssl", "S3 use SSL",
	                             EnvironmentBoolean(AWSEnvironmentCredentialsProvider::DUCKDB_USE_SSL_ENV_VAR, true));
	options.Boolean("s3_use_global_endpoint",
	                "Address S3 buckets of unknown region through s3.amazonaws.com, which routes to their "
	                "region and reports a wrong region in a way a browser can read",
	                S3AuthConfig::USE_GLOBAL_ENDPOINT_DEFAULT);
	options.Deprecated().Varchar("s3_kms_key_id", "S3 KMS Key ID",
	                             EnvironmentValue({AWSEnvironmentCredentialsProvider::DUCKDB_KMS_KEY_ID_ENV_VAR}));
	options.Deprecated().Boolean("s3_url_compatibility_mode", "Disable Globs and Query Parameters on S3 URLs", false);
	options.Deprecated().Boolean(
	    "s3_requester_pays", "S3 use requester pays mode",
	    EnvironmentBoolean(AWSEnvironmentCredentialsProvider::DUCKDB_REQUESTER_PAYS_ENV_VAR, false));
	options.Deprecated().Varchar("gcs_user_project", "GCS billing project for Requester Pays");
	options.VarcharList("s3_url_scheme_aliases",
	                    "Additional URL schemes routed to the S3-compatible filesystem (e.g. ['oss', 'cos']). "
	                    "Can only be set globally; secrets for aliased schemes need an explicit SCOPE.",
	                    SetURLSchemeAliases, cxx::SettingScope::GLOBAL);
	options.Boolean("s3_allow_recursive_globbing",
	                "Whether globs on S3-like storage are optimized with recursive strategy (alternative is listing)",
	                true);
	options.UBigInt("s3_list_concurrency",
	                "Maximum number of concurrent LIST requests issued while expanding an S3 glob. The window is also "
	                "bounded by async_threads + 1 and shrinks automatically when the server throttles.",
	                S3Settings::DEFAULT_LIST_CONCURRENCY, ValidateListConcurrency);
	options.Varchar("s3_uploader_max_filesize", "Maximum size of an S3 upload", "80GB");
	options.UBigInt("s3_uploader_max_parts_per_file", "Maximum number of parts in an S3 multipart upload", 10000);
	options.Boolean("s3_version_id_pinning", "Pin S3 reads to a specific object version for consistency", false);
	options.Boolean("merge_http_secret_into_s3_request", "Merges HTTP secret parameters into S3 requests", true);
	options.Boolean("httpfs_enable_credential_refresh", "Enable credential refresh for HTTPFS S3 secrets", true);
	options.Boolean("enable_global_s3_configuration", "Automatically fetch AWS credentials from environment variables.",
	                true);
}

bool S3Settings::URLParametersEnabled(optional_ptr<FileOpener>) {
	return url_parameters_state.load() == static_cast<uint8_t>(URLParametersState::ENABLED);
}

string S3Settings::LegacyURLBehaviorHint() {
	return StringUtil::Format(
	    "\nS3 URL parameters are disabled by default: '?' and the following text are part of the object key. "
	    "If this workflow requires legacy behavior, opt in with SET %s = true. "
	    "URL compatibility mode must also be disabled to interpret URL parameters. "
	    "The setting cannot be re-enabled in this database instance after it has been explicitly set to false.",
	    URL_PARAMETERS_OPTION);
}

} // namespace httpfs_stable
} // namespace duckdb
