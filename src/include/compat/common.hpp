#pragma once

// Engine-free replacements for the small parts of DuckDB's internal headers that the extension used before it moved
// to the stable C++ API. Everything lives in namespace duckdb of the extension; the stable API is in duckdb::cxx.

#include "duckdb_cpp.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#define DUCKDB_API
#define DUCKDB_EXCLUDES(...)
#define DUCKDB_GUARDED_BY(...)
#define DUCKDB_REQUIRES(...)
#define DUCKDB_ACQUIRE(...)
#define DUCKDB_RELEASE(...)
#define DUCKDB_NO_THREAD_SAFETY_ANALYSIS
#define DUCKDB_UNUSED(x) (void)(x)

#ifndef D_ASSERT
#ifdef NDEBUG
#define D_ASSERT(condition) (void)sizeof(condition)
#else
#include <cassert>
#define D_ASSERT(condition) assert(condition)
#endif
#endif

namespace duckdb {
inline namespace httpfs_stable {

using std::array;
using std::atomic;
using std::enable_shared_from_this;
using std::exception;
using std::function;
using std::map;
using std::multimap;
using std::mutex;
using std::pair;
using std::set;
using std::shared_ptr;
using std::string;
using std::string_view;
using std::to_string;
using std::unique_ptr;
using std::unordered_map;
using std::unordered_set;
using std::vector;
using std::weak_ptr;
using std::chrono::steady_clock;
using std::chrono::time_point;

template <class T>
using optional = std::optional<T>;
constexpr auto nullopt = std::nullopt;

using std::lock_guard;
using std::unique_lock;

template <class T>
using reference = std::reference_wrapper<T>;

using idx_t = uint64_t;
using data_ptr_t = uint8_t *;
using const_data_ptr_t = const uint8_t *;
using data_t = uint8_t;
using hash_t = uint64_t;

struct DConstants {
	static constexpr const idx_t INVALID_INDEX = idx_t(-1);
};

template <class T, class... ARGS>
unique_ptr<T> make_uniq(ARGS &&...args) { // NOLINT: mimic std style
	return unique_ptr<T>(new T(std::forward<ARGS>(args)...));
}

template <class T, class... ARGS>
shared_ptr<T> make_shared_ptr(ARGS &&...args) { // NOLINT: mimic std style
	return std::make_shared<T>(std::forward<ARGS>(args)...);
}

template <class T>
inline T MinValue(T a, T b) {
	return a < b ? a : b;
}
template <class T>
inline T MaxValue(T a, T b) {
	return a > b ? a : b;
}

template <class T>
struct NumericLimits {
	static constexpr T Maximum() {
		return std::numeric_limits<T>::max();
	}
	static constexpr T Minimum() {
		return std::numeric_limits<T>::lowest();
	}
};

template <class TO, class FROM>
TO NumericCast(FROM value) {
	return static_cast<TO>(value);
}

inline data_ptr_t data_ptr_cast(void *src) { // NOLINT: mimic std style
	return reinterpret_cast<data_ptr_t>(src);
}
inline const_data_ptr_t const_data_ptr_cast(const void *src) { // NOLINT: mimic std style
	return reinterpret_cast<const_data_ptr_t>(src);
}
inline char *char_ptr_cast(void *src) { // NOLINT: mimic std style
	return reinterpret_cast<char *>(src);
}
inline const char *const_char_ptr_cast(const void *src) { // NOLINT: mimic std style
	return reinterpret_cast<const char *>(src);
}

//! A pointer that may be null, used for borrowed references
template <class T>
class optional_ptr { // NOLINT: mimic std style
public:
	optional_ptr() noexcept : ptr(nullptr) {
	}
	optional_ptr(std::nullptr_t) noexcept : ptr(nullptr) { // NOLINT: allow implicit
	}
	optional_ptr(T *ptr_p) : ptr(ptr_p) { // NOLINT: allow implicit
	}
	optional_ptr(T &ref) : ptr(&ref) { // NOLINT: allow implicit
	}
	template <class U>
	optional_ptr(const unique_ptr<U> &ptr_p) : ptr(ptr_p.get()) { // NOLINT: allow implicit
	}
	template <class U>
	optional_ptr(const shared_ptr<U> &ptr_p) : ptr(ptr_p.get()) { // NOLINT: allow implicit
	}

	operator bool() const { // NOLINT: allow implicit
		return ptr != nullptr;
	}
	T &operator*() const {
		return *get();
	}
	T *operator->() const {
		return get();
	}
	T *get() const { // NOLINT: mimic std style
		if (!ptr) {
			throw cxx::InternalException("Attempting to dereference an optional pointer that is not set");
		}
		return ptr;
	}
	bool operator==(const optional_ptr<T> &rhs) const {
		return ptr == rhs.ptr;
	}
	bool operator!=(const optional_ptr<T> &rhs) const {
		return ptr != rhs.ptr;
	}

private:
	T *ptr;
};

class optional_idx { // NOLINT: mimic std style
public:
	constexpr optional_idx() {
	}
	constexpr optional_idx(idx_t index_p) : index(index_p) { // NOLINT: allow implicit
	}
	static optional_idx Invalid() {
		return optional_idx();
	}
	bool IsValid() const {
		return index.has_value();
	}
	void SetInvalid() {
		index.reset();
	}
	idx_t GetIndex() const {
		if (!index.has_value()) {
			throw cxx::InternalException("Attempting to get the index of an optional_idx that is not set");
		}
		return *index;
	}
	bool operator==(const optional_idx &rhs) const {
		return index == rhs.index;
	}
	bool operator!=(const optional_idx &rhs) const {
		return index != rhs.index;
	}

private:
	std::optional<idx_t> index;
};

//! Mutexes: the thread-safety annotations of the engine are not available, so these are the plain primitives
using annotated_mutex = std::mutex;
template <class T>
using annotated_lock_guard = std::lock_guard<T>;
template <class T>
using annotated_unique_lock = std::unique_lock<T>;

template <class TARGET, class SOURCE>
void DynamicCastCheck(SOURCE *) {
}

//! Microseconds since the epoch, as DuckDB's timestamp_t
struct timestamp_t { // NOLINT: mimic engine style
	int64_t value = 0;

	timestamp_t() = default;
	explicit constexpr timestamp_t(int64_t value_p) : value(value_p) {
	}
	static constexpr timestamp_t infinity() { // NOLINT: mimic engine style
		return timestamp_t(std::numeric_limits<int64_t>::max());
	}
	static constexpr timestamp_t ninfinity() { // NOLINT: mimic engine style
		return timestamp_t(-std::numeric_limits<int64_t>::max());
	}
	bool operator==(const timestamp_t &rhs) const {
		return value == rhs.value;
	}
	bool operator!=(const timestamp_t &rhs) const {
		return value != rhs.value;
	}
	bool operator<(const timestamp_t &rhs) const {
		return value < rhs.value;
	}
	bool operator<=(const timestamp_t &rhs) const {
		return value <= rhs.value;
	}
	bool operator>(const timestamp_t &rhs) const {
		return value > rhs.value;
	}
	bool operator>=(const timestamp_t &rhs) const {
		return value >= rhs.value;
	}
};

struct Interval {
	static constexpr int64_t MICROS_PER_SEC = 1000000;
};

struct Timestamp {
	static timestamp_t GetCurrentTimestamp() { // NOLINT: mimic engine style
		auto now = std::chrono::system_clock::now();
		return timestamp_t(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count());
	}
};

//! Parses an HTTP date such as "Sun, 06 Nov 1994 08:49:37 GMT"
bool TryParseHTTPDate(const string &text, timestamp_t &result);
//! Formats a timestamp as UTC with strftime directives
string FormatTimestamp(timestamp_t timestamp, const char *format);
//! Matches a text against a glob pattern with *, ?, [...] and backslash escapes
bool GlobMatch(const char *text, idx_t text_len, const char *pattern, idx_t pattern_len);
//! Parses an ISO 8601 UTC timestamp such as 2024-01-31T10:20:30.000Z
bool TryParseISOTimestamp(const string &text, timestamp_t &result);

struct TryAddOperator { // NOLINT: mimic engine style
	static bool Operation(int64_t left, int64_t right, int64_t &result) {
		return !__builtin_add_overflow(left, right, &result);
	}
};
struct TrySubtractOperator { // NOLINT: mimic engine style
	static bool Operation(int64_t left, int64_t right, int64_t &result) {
		return !__builtin_sub_overflow(left, right, &result);
	}
	static bool Operation(timestamp_t left, timestamp_t right, int64_t &result) {
		return !__builtin_sub_overflow(left.value, right.value, &result);
	}
};
struct TryMultiplyOperator { // NOLINT: mimic engine style
	static bool Operation(int64_t left, int64_t right, int64_t &result) {
		return !__builtin_mul_overflow(left, right, &result);
	}
};

//! Monotonic clock time point, which is used to measure intervals
class TimePoint {
public:
	TimePoint() : value(steady_clock::now()) {
	}
	static TimePoint Tick() {
		return TimePoint(steady_clock::now());
	}
	static int64_t GetTickMs() {
		return std::chrono::duration_cast<std::chrono::milliseconds>(steady_clock::now().time_since_epoch()).count();
	}
	static double ElapsedSeconds(const TimePoint &start, const TimePoint &end) {
		return std::chrono::duration<double>(end.value - start.value).count();
	}
	static int64_t ElapsedMillis(const TimePoint &start, const TimePoint &end) {
		return std::chrono::duration_cast<std::chrono::milliseconds>(end.value - start.value).count();
	}
	static int64_t ElapsedMicros(const TimePoint &start, const TimePoint &end) {
		return std::chrono::duration_cast<std::chrono::microseconds>(end.value - start.value).count();
	}
	static int64_t ElapsedNanos(const TimePoint &start, const TimePoint &end) {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(end.value - start.value).count();
	}
	double ElapsedSeconds() const {
		return ElapsedSeconds(value_as_point(), Tick());
	}
	int64_t ElapsedMillis() const {
		return ElapsedMillis(value_as_point(), Tick());
	}
	int64_t ElapsedMicros() const {
		return ElapsedMicros(value_as_point(), Tick());
	}
	int64_t ElapsedNanos() const {
		return ElapsedNanos(value_as_point(), Tick());
	}

private:
	explicit TimePoint(time_point<steady_clock> value_p) : value(value_p) {
	}
	const TimePoint &value_as_point() const {
		return *this;
	}

	time_point<steady_clock> value;
};

} // namespace httpfs_stable
} // namespace duckdb
