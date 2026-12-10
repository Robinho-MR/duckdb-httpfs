#include "duckdb_cpp_extension.hpp"

#include "compat/compat.hpp"
#include "create_secret_functions.hpp"
#include "http/http_settings.hpp"
#include "httpfs_vfs.hpp"
#include "s3/s3_settings.hpp"

DUCKDB_CPP_EXTENSION_ENTRYPOINT(duckdb::cxx::Extension &extension, duckdb::cxx::Context &context) {
	// loading an extension that a restarted database already loaded must not register everything twice
	if (context.GetConfig().TryGetOption("http_timeout")) {
		return;
	}
	auto &factory = context.GetFactory();

	duckdb::HTTPSettings::Register(extension, factory);
	duckdb::S3Settings::Register(extension, factory);

	duckdb::CreateS3SecretFunctions::Register(extension, factory);
	duckdb::CreateBearerTokenFunctions::Register(extension, factory);

	// the callbacks of a file system keep it alive for as long as the database
	duckdb::RegisterFileSystems(extension);
}
