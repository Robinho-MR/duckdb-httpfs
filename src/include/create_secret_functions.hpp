#pragma once

#include "compat/compat.hpp"

namespace duckdb {
inline namespace httpfs_stable {

struct CreateS3SecretFunctions {
public:
	//! Registers the secret types s3, r2, gcs and aws
	static void Register(cxx::Extension &extension, cxx::Factory &factory);

	//! Creates the secret again from the options it keeps in refresh_info, replacing it. False when it has none.
	static bool TryRefreshS3Secret(cxx::Context &context, const cxx::Secret &secret_to_refresh);

protected:
	//! The create callback of the config provider of the S3 secret types
	static void CreateS3SecretFromConfig(cxx::SecretFunction::CreateInput &input);
	static void RegisterCreateSecretFunction(cxx::Extension &extension, cxx::Factory &factory, const string &type);
};

struct CreateBearerTokenFunctions {
public:
	//! Registers the huggingface secret type
	static void Register(cxx::Extension &extension, cxx::Factory &factory);

protected:
	static void CreateBearerSecretFromConfig(cxx::SecretFunction::CreateInput &input);
	static void CreateHuggingFaceSecretFromCredentialChain(cxx::SecretFunction::CreateInput &input);

public:
	static constexpr const char *HUGGINGFACE_TYPE = "huggingface";
};

} // namespace httpfs_stable
} // namespace duckdb
