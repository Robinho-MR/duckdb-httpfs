cmake_minimum_required(VERSION 3.5...3.29)

set(TARGET_NAME httpfs)
project(HTTPFsExtension)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

include_directories(src/include)
include_directories(${DUCKDB_MODULE_BASE_DIR}/tools/cpp)

find_package(OpenSSL REQUIRED)
find_package(CURL REQUIRED)
include_directories(${OPENSSL_INCLUDE_DIR})
include_directories(${CURL_INCLUDE_DIRS})

file(GLOB_RECURSE EXTENSION_SOURCES CONFIGURE_DEPENDS src/*.cpp)

# The extension is written against the stable C++ API; the loadable flavor links its C-API-backed archive
build_loadable_extension_capi_unstable(${TARGET_NAME} "" ${EXTENSION_SOURCES})
target_link_libraries(${TARGET_NAME}_loadable_extension duckdb_cpp_api_loadable
                      ${CURL_LIBRARIES} ${OPENSSL_LIBRARIES})
target_compile_definitions(${TARGET_NAME}_loadable_extension
                           PRIVATE DUCKDB_CPP_API_LOADABLE)

# The static flavor is part of the DuckDB binaries
build_static_extension_capi_unstable(${TARGET_NAME} "" ${EXTENSION_SOURCES})
target_link_libraries(${TARGET_NAME}_extension duckdb_cpp_api ${CURL_LIBRARIES}
                      ${OPENSSL_LIBRARIES})
