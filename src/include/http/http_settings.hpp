#pragma once

#include "compat/compat.hpp"

namespace duckdb {

struct HTTPSettings {
	static void Register(cxx::Extension &extension, cxx::Factory &factory);
};

} // namespace duckdb
