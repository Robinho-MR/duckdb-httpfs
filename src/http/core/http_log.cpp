#include "http/core/http_util.hpp"
#include "compat/logger.hpp"

namespace duckdb {
inline namespace httpfs_stable {

static const char *const REQUEST_HEADER_ALLOW_LIST[] = {"accept",
                                                        "accept-charset",
                                                        "accept-encoding",
                                                        "accept-language",
                                                        "connection",
                                                        "content-encoding",
                                                        "content-language",
                                                        "content-length",
                                                        "content-type",
                                                        "date",
                                                        "expect",
                                                        "if-modified-since",
                                                        "if-unmodified-since",
                                                        "max-forwards",
                                                        "range",
                                                        "te",
                                                        "trailer",
                                                        "upgrade",
                                                        "user-agent",
                                                        "cache-control",
                                                        "transfer-encoding",
                                                        "x-amz-date",
                                                        "x-amz-request-payer",
                                                        "x-amz-server-side-encryption",
                                                        "x-amz-target"};

static const char *const RESPONSE_HEADER_ALLOW_LIST[] = {"accept",
                                                         "accept-encoding",
                                                         "accept-ranges",
                                                         "allow",
                                                         "connection",
                                                         "content-encoding",
                                                         "content-language",
                                                         "content-length",
                                                         "content-range",
                                                         "content-type",
                                                         "date",
                                                         "last-modified",
                                                         "retry-after",
                                                         "server",
                                                         "trailer",
                                                         "upgrade",
                                                         "vary",
                                                         "age",
                                                         "cache-control",
                                                         "expires",
                                                         "transfer-encoding",
                                                         "x-amz-bucket-region",
                                                         "x-amz-server-side-encryption"};

template <idx_t N>
static bool IsAllowed(const char *const (&allow_list)[N], const string &header) {
	for (auto entry : allow_list) {
		if (StringUtil::CIEquals(entry, header)) {
			return true;
		}
	}
	return false;
}

//! Quotes a string the way the text form of a nested value does, which the engine casts back to the log type
static string Quote(const string &text) {
	string result = "\"";
	for (char c : text) {
		if (c == '"' || c == '\\') {
			result += '\\';
		}
		result += c;
	}
	return result + "\"";
}

template <idx_t N>
static string HeadersText(const HTTPHeaders &headers, const char *const (&allow_list)[N], bool redact) {
	string result = "{";
	case_insensitive_set_t seen;
	bool first = true;
	for (auto &header : headers) {
		if (!seen.insert(header.first).second) {
			continue;
		}
		if (!first) {
			result += ", ";
		}
		first = false;
		auto allow_value = !redact || IsAllowed(allow_list, header.first);
		result += Quote(header.first) + "=" + Quote(allow_value ? header.second : HTTPLogType::REDACTED_VALUE);
	}
	return result + "}";
}

static string FractionDigits(int64_t micros) {
	auto fraction = micros % 1000000;
	if (fraction < 0) {
		fraction += 1000000;
	}
	auto digits = std::to_string(fraction);
	return string(6 - digits.size(), '0') + digits;
}

static string BuildLogURL(const BaseRequest &request, bool redact) {
	if (!redact) {
		return request.proto_host_port + request.path;
	}
	string url;
	const auto pos_at = request.proto_host_port.rfind('@');
	if (pos_at != string::npos) {
		auto pos_proto_end = request.proto_host_port.find("://");
		pos_proto_end = pos_proto_end == string::npos ? 0 : pos_proto_end + 3;
		url.append(request.proto_host_port, 0, pos_proto_end);
		url.append(HTTPLogType::REDACTED_VALUE);
		url.append(request.proto_host_port, pos_at, string::npos);
	} else {
		url += request.proto_host_port;
	}
	const auto pos_end_of_path = request.path.find_first_of("?#");
	if (pos_end_of_path == string::npos) {
		url += request.path;
	} else {
		url.append(request.path, 0, pos_end_of_path + 1);
		url.append(HTTPLogType::REDACTED_VALUE);
	}
	return url;
}

static const char *RequestTypeString(RequestType type) {
	switch (type) {
	case RequestType::GET_REQUEST:
		return "GET";
	case RequestType::PUT_REQUEST:
		return "PUT";
	case RequestType::HEAD_REQUEST:
		return "HEAD";
	case RequestType::DELETE_REQUEST:
		return "DELETE";
	case RequestType::POST_REQUEST:
		return "POST";
	case RequestType::OPTIONS_REQUEST:
		return "OPTIONS";
	case RequestType::PATCH_REQUEST:
		return "PATCH";
	}
	return "UNKNOWN";
}

string HTTPLogType::ConstructLogMessage(BaseRequest &request, optional_ptr<HTTPResponse> response,
                                        bool redact_http_logs) {
	string result = "{\"request\": {";
	result += "\"type\": " + Quote(RequestTypeString(request.type));
	result += ", \"url\": " + Quote(BuildLogURL(request, redact_http_logs));
	result += ", \"start_time\": ";
	if (request.have_request_timing) {
		auto start_micros = request.request_system_start.value;
		result += Quote(FormatTimestamp(request.request_system_start, "%Y-%m-%d %H:%M:%S") + "." +
		                FractionDigits(start_micros) + "+00");
		result += ", \"duration_ms\": " + std::to_string(TimePoint::ElapsedMillis(request.request_monotonic_start,
		                                                                          request.request_monotonic_end));
		result += ", \"duration_us\": " + std::to_string(TimePoint::ElapsedMicros(request.request_monotonic_start,
		                                                                          request.request_monotonic_end));
	} else {
		result += "NULL, \"duration_ms\": NULL, \"duration_us\": NULL";
	}
	result += ", \"request_body_length\": ";
	result += request.request_body_length ? std::to_string(request.request_body_length) : "NULL";
	result += ", \"headers\": " + HeadersText(request.headers, REQUEST_HEADER_ALLOW_LIST, redact_http_logs);
	result += "}, \"response\": ";
	if (response) {
		result += "{\"status\": " + Quote(HTTPStatusToLogString(response->status));
		result += ", \"reason\": " +
		          Quote(response->reason.empty() ? response->GetRequestError().ToString() : response->reason);
		result += ", \"headers\": " + HeadersText(response->headers, RESPONSE_HEADER_ALLOW_LIST, redact_http_logs);
		result += "}";
	} else {
		result += "NULL";
	}
	return result + "}";
}

} // namespace httpfs_stable
} // namespace duckdb
