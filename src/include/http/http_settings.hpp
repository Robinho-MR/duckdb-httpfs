#pragma once

#include "compat/compat.hpp"

namespace duckdb {
inline namespace httpfs_stable {

struct HTTPSettings {
	static void Register(cxx::Extension &extension, cxx::Factory &factory);
};

} // namespace httpfs_stable
} // namespace duckdb
