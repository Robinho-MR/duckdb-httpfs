#pragma once

#include "compat/common.hpp"
#include "duckdb_cpp.hpp"

#include <memory>

namespace duckdb {
inline namespace httpfs_stable {

//! The AES-GCM and AES-CTR cryptography of OpenSSL, which DuckDB encrypts with once the extension is loaded
std::unique_ptr<cxx::CryptoProvider> CreateOpenSSLCryptoProvider();

} // namespace httpfs_stable
} // namespace duckdb
