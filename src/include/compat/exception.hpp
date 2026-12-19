#pragma once

#include "compat/string_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

struct Exception {
	//! Formats like the engine: a message without parameters is taken as it is
	template <typename... ARGS>
	static string ConstructMessage(const string &msg, ARGS... params) {
		return StringUtil::Format(msg, params...);
	}
	static string ConstructMessage(const string &msg) {
		return msg;
	}
};

#define DUCKDB_COMPAT_EXCEPTION(NAME)                                                                                  \
	class NAME : public cxx::NAME {                                                                                    \
	public:                                                                                                            \
		explicit NAME(const string &msg) : cxx::NAME(msg) {                                                            \
		}                                                                                                              \
		template <typename... ARGS>                                                                                    \
		explicit NAME(const string &msg, ARGS... params)                                                               \
		    : cxx::NAME(duckdb::Exception::ConstructMessage(msg, params...)) {                                         \
		}                                                                                                              \
	};

DUCKDB_COMPAT_EXCEPTION(InvalidInputException)
DUCKDB_COMPAT_EXCEPTION(InternalException)
DUCKDB_COMPAT_EXCEPTION(IOException)
DUCKDB_COMPAT_EXCEPTION(PermissionException)
DUCKDB_COMPAT_EXCEPTION(NotImplementedException)
DUCKDB_COMPAT_EXCEPTION(OutOfMemoryException)
DUCKDB_COMPAT_EXCEPTION(InterruptException)
DUCKDB_COMPAT_EXCEPTION(ConversionException)
DUCKDB_COMPAT_EXCEPTION(FileNotFoundException)

//! The engine reports a setting it cannot honor as an invalid configuration; the stable API has no such type
class InvalidConfigurationException : public cxx::InvalidInputException {
public:
	explicit InvalidConfigurationException(const string &msg) : cxx::InvalidInputException(msg) {
	}
	template <typename... ARGS>
	explicit InvalidConfigurationException(const string &msg, ARGS... params)
	    : cxx::InvalidInputException(duckdb::Exception::ConstructMessage(msg, params...)) {
	}
};

//! An HTTP request that failed. The status, reason, body and headers of the response stay readable for the code of
//! the extension that decides on them; the engine receives the message
class HTTPException : public cxx::HTTPException {
public:
	explicit HTTPException(const string &message) : cxx::HTTPException(message) {
	}
	HTTPException(const string &message, int status_code_p, string body_p, string reason_p,
	              multimap<string, string> headers_p)
	    : cxx::HTTPException(WithResponse(message, status_code_p, body_p, reason_p, headers_p)),
	      status_code(status_code_p), response_body(std::move(body_p)), reason(std::move(reason_p)),
	      headers(std::move(headers_p)) {
	}
	template <class RESPONSE, typename... ARGS,
	          typename = decltype(static_cast<int>(std::declval<RESPONSE &>().status))>
	explicit HTTPException(RESPONSE &response, const string &msg, ARGS... params)
	    : HTTPException(duckdb::Exception::ConstructMessage(msg, params...), static_cast<int>(response.status),
	                    response.body, response.reason, ToMap(response.headers)) {
	}

	int GetStatusCode() const {
		return status_code;
	}
	const string &GetResponseBody() const {
		return response_body;
	}
	const string &GetReason() const {
		return reason;
	}
	const multimap<string, string> &GetHeaders() const {
		return headers;
	}

private:
	//! The engine receives the response with the message: its first value of each header name
	static cxx::HTTPException WithResponse(const string &message, int status_code, const string &body,
	                                       const string &reason, const multimap<string, string> &headers) {
		std::vector<std::pair<string, string>> first_values;
		case_insensitive_set_t seen;
		for (auto &header : headers) {
			if (seen.insert(header.first).second) {
				first_values.emplace_back(header.first, header.second);
			}
		}
		return cxx::HTTPException::FromResponse(message, status_code, reason, body, first_values);
	}

	template <class HEADERS>
	static multimap<string, string> ToMap(const HEADERS &source) {
		multimap<string, string> result;
		for (auto &entry : source) {
			result.emplace(entry.first, entry.second);
		}
		return result;
	}

	int status_code = 0;
	string response_body;
	string reason;
	multimap<string, string> headers;
};

} // namespace httpfs_stable
} // namespace duckdb
