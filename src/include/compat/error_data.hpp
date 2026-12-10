#pragma once

#include "compat/common.hpp"
#include "compat/exception.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! A captured exception, kept to be thrown again later, possibly with more context
class ErrorData {
public:
	ErrorData(const std::exception &ex) { // NOLINT: allow implicit conversion
		message = ex.what();
		auto engine_exception = dynamic_cast<const cxx::Exception *>(&ex);
		if (engine_exception) {
			code = engine_exception->GetCode();
			if (!engine_exception->GetRawMessage().empty()) {
				message = engine_exception->GetRawMessage();
			}
		}
		auto http_exception = dynamic_cast<const HTTPException *>(&ex);
		if (http_exception) {
			is_http = true;
			status_code = http_exception->GetStatusCode();
			response_body = http_exception->GetResponseBody();
			reason = http_exception->GetReason();
			headers = http_exception->GetHeaders();
		}
	}

	//! The message without the prefix naming the kind of exception
	const string &RawMessage() const {
		return message;
	}
	int Type() const {
		return code;
	}
	//! The HTTP details of the exception, by name: "status_code" and "response_body"
	unordered_map<string, string> ExtraInfo() const {
		unordered_map<string, string> result;
		if (is_http) {
			result["status_code"] = std::to_string(status_code);
			result["response_body"] = response_body;
		}
		return result;
	}
	//! The same error with another message
	ErrorData WithMessage(string new_message) const {
		ErrorData result(*this);
		result.message = std::move(new_message);
		return result;
	}

	[[noreturn]] void Throw(const string &prefix = "") const {
		if (is_http) {
			throw HTTPException(prefix + message, status_code, response_body, reason, headers);
		}
		throw cxx::Exception(code, prefix + message, prefix + message);
	}

private:
	int code = cxx::InternalException("").GetCode();
	string message;
	bool is_http = false;
	int status_code = 0;
	string response_body;
	string reason;
	multimap<string, string> headers;
};

} // namespace httpfs_stable
} // namespace duckdb
