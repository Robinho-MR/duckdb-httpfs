#include "compat/compat.hpp"
#include "compat/options.hpp"
#include "http/http_settings.hpp"

#include "http/httpfs_client.hpp"
#include "http/httpfs_curl_client.hpp"

namespace duckdb {
inline namespace httpfs_stable {

static void UpdateCACertFile(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	if (value.IsNull()) {
		throw InvalidInputException("NULL is not a valid option for ca_cert_file");
	}
	auto text = value.Get<cxx::varchar_t>();
	if (text.size() == 0) {
		return;
	}
	input.SetValue(cxx::Value::Create(
	    input.GetContext().GetFactory(),
	    cxx::varchar_t(input.GetContext().GetFileSystem().Canonicalize(string(text.data(), text.size())).c_str())));
}

static void UpdateClientImplementation(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	if (value.IsNull()) {
		throw InvalidInputException("NULL is not a valid option for httpfs_client_implementation");
	}
	auto text = value.Get<cxx::varchar_t>();
	string implementation(text.data(), text.size());
	if (implementation != "curl" && implementation != "default" && implementation != "httplib") {
		throw InvalidInputException(
		    "Unsupported option for httpfs_client_implementation, only `curl`, `httplib` and `default` are currently "
		    "supported");
	}
	if (implementation == "httplib") {
		input.GetContext().Log(cxx::LogLevel::LOG_WARNING,
		                       "The 'httplib' client implementation is deprecated and will be removed in a future "
		                       "release; use 'curl' (the default) instead.");
	}
}

static void UpdateExtraHTTPHeaders(cxx::CustomOption::UpdateInput &input) {
	auto value = input.GetValue();
	if (value.IsNull()) {
		throw InvalidInputException("NULL is not a valid option for extra_http_headers");
	}
	for (idx_t i = 0; i + 1 < value.GetChildCount(); i += 2) {
		if (value.GetChild(i + 1).IsNull()) {
			auto key = value.GetChild(i).Get<cxx::varchar_t>();
			throw InvalidInputException("extra_http_headers value for \"%s\" must not be NULL",
			                            string(key.data(), key.size()));
		}
	}
}

void HTTPSettings::Register(cxx::Extension &extension, cxx::Factory &factory) {
	OptionRegistrar options(extension, factory);
	options.UBigInt("http_timeout", "HTTP timeout read/write/connection/retry (in seconds)",
	                HTTPParams::DEFAULT_TIMEOUT_SECONDS);
	options.UBigInt("http_retries", "HTTP retries on I/O error", HTTPParams::DEFAULT_RETRIES);
	options.UBigInt("http_retry_wait_ms", "Time between retries", HTTPParams::DEFAULT_RETRY_WAIT_MS);
	options.Float("http_retry_backoff", "Backoff factor for exponentially increasing retry wait time",
	              HTTPParams::DEFAULT_RETRY_BACKOFF);
	options.Boolean("http_keep_alive",
	                "Keep alive connections. Setting this to false can help when running into connection failures",
	                HTTPParams::DEFAULT_KEEP_ALIVE);
	options.HeaderMap("extra_http_headers", "Extra HTTP headers added to every request", UpdateExtraHTTPHeaders);
	options.Boolean("force_download", "Forces upfront download of file", false);
	options.UBigInt("force_download_threshold", "Forces upfront download of files smaller than the given size in bytes",
	                0);
	options.Boolean("auto_fallback_to_full_download",
	                "Allows automatically falling back to full file downloads when possible.", true);
	options.Boolean("allow_asterisks_in_http_paths", "Allow '*' character in URLs users can query", false);
	options.Deprecated().Boolean("enable_curl_server_cert_verification",
	                             "Enable server side certificate verification for CURL backend.", true);
	options.Boolean("enable_server_cert_verification", "Enable server side certificate verification.", false);
	options.Varchar("ca_cert_file", "Path to a custom certificate file for self-signed certificates.", "",
	                UpdateCACertFile);
	options.Debug().Boolean("unsafe_disable_etag_checks", "Disable checks on ETag consistency", false);
	options.Debug().UBigInt("hf_max_per_page", "Debug option to limit number of items returned in list requests", 0);
	options.Varchar("httpfs_client_implementation", "Select which HTTP client implementation is used", "default",
	                UpdateClientImplementation, cxx::SettingScope::GLOBAL);
	options.Boolean("httpfs_connection_caching", "Enable connection caching for HTTP requests", true, nullptr,
	                cxx::SettingScope::GLOBAL);
}

} // namespace httpfs_stable
} // namespace duckdb
