#include "duckdb_cpp_extension.hpp"

#include "compat/compat.hpp"
#include "create_secret_functions.hpp"
#include "crypto_provider.hpp"
#include "http/http_settings.hpp"
#include "http/httpfs_client.hpp"
#include "http/httpfs_engine_client.hpp"
#include "httpfs_vfs.hpp"
#include "s3/s3_settings.hpp"

DUCKDB_CPP_EXTENSION_ENTRYPOINT(duckdb::cxx::Extension &extension, duckdb::cxx::Context &context) {
	auto &factory = context.GetFactory();

	// the options of a restarted database outlive the extension that registered them
	if (!context.GetConfig().TryGetOption("http_timeout")) {
		duckdb::HTTPSettings::Register(extension, factory);
		duckdb::S3Settings::Register(extension, factory);
	}

	duckdb::CreateS3SecretFunctions::Register(extension, factory);
	duckdb::CreateBearerTokenFunctions::Register(extension, factory);

	// the callbacks of a file system keep it alive for as long as the database
	duckdb::RegisterFileSystems(extension);

	// DuckDB's own HTTP requests, e.g. extension installs, go through curl like those of the file systems
	extension.RegisterHttpClient(factory, duckdb::HTTPFSUtil::GetHTTPUtil(nullptr).GetName(),
	                             duckdb::CreateHTTPFSEngineClient());

	try {
		auto log_type = duckdb::cxx::LogType::Create(factory);
		log_type.SetName(duckdb::HTTPFSInfoLogType::NAME).SetLevel(duckdb::cxx::LogLevel::LOG_INFO);
		extension.Register(log_type);
	} catch (std::exception &) {
		// a database that loads the extension twice keeps the type it registered the first time
	}

	// encryption needs a provider DuckDB considers secure, which the built-in one is not
	try {
		extension.RegisterCryptoProvider(factory, duckdb::CreateOpenSSLCryptoProvider());
	} catch (std::exception &) {
		// the database already has a crypto provider, which keeps being used
	}
}
