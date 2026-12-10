#pragma once

#include "compat/compat.hpp"

namespace duckdb {

//! Registers the HTTP, S3 and HuggingFace file systems with the engine
void RegisterFileSystems(cxx::Extension &extension);

} // namespace duckdb
