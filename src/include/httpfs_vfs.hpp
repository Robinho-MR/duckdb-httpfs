#pragma once

#include "compat/compat.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! Registers the HTTP, S3 and HuggingFace file systems with the engine
void RegisterFileSystems(cxx::Extension &extension);

} // namespace httpfs_stable
} // namespace duckdb
