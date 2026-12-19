#pragma once

#include "compat/common.hpp"
#include "duckdb_cpp.hpp"

#include <memory>

namespace duckdb {
inline namespace httpfs_stable {

//! The HTTP client DuckDB sends its own requests with once the extension is
//! loaded (extension installation, the REST calls of catalogs such as iceberg
//! and unity_catalog): httpfs's curl client, with its settings and secrets
std::unique_ptr<cxx::HttpClient> CreateHTTPFSEngineClient();

} // namespace httpfs_stable
} // namespace duckdb
