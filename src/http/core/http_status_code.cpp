#include "compat/compat.hpp"
#include "http/core/http_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

HTTPStatusCode HTTPUtil::ToStatusCode(int32_t status_code) {
	if (status_code < 100 || status_code > 599) {
		return HTTPStatusCode::INVALID;
	}
	return static_cast<HTTPStatusCode>(status_code);
}

string HTTPUtil::GetStatusMessage(HTTPStatusCode status) {
	switch (status) {
	case HTTPStatusCode::Continue_100:
		return "Continue";
	case HTTPStatusCode::SwitchingProtocol_101:
		return "Switching Protocol";
	case HTTPStatusCode::Processing_102:
		return "Processing";
	case HTTPStatusCode::EarlyHints_103:
		return "Early Hints";
	case HTTPStatusCode::OK_200:
		return "OK";
	case HTTPStatusCode::Created_201:
		return "Created";
	case HTTPStatusCode::Accepted_202:
		return "Accepted";
	case HTTPStatusCode::NonAuthoritativeInformation_203:
		return "Non-Authoritative Information";
	case HTTPStatusCode::NoContent_204:
		return "No Content";
	case HTTPStatusCode::ResetContent_205:
		return "Reset Content";
	case HTTPStatusCode::PartialContent_206:
		return "Partial Content";
	case HTTPStatusCode::MultiStatus_207:
		return "Multi-Status";
	case HTTPStatusCode::AlreadyReported_208:
		return "Already Reported";
	case HTTPStatusCode::IMUsed_226:
		return "IM Used";
	case HTTPStatusCode::MultipleChoices_300:
		return "Multiple Choices";
	case HTTPStatusCode::MovedPermanently_301:
		return "Moved Permanently";
	case HTTPStatusCode::Found_302:
		return "Found";
	case HTTPStatusCode::SeeOther_303:
		return "See Other";
	case HTTPStatusCode::NotModified_304:
		return "Not Modified";
	case HTTPStatusCode::UseProxy_305:
		return "Use Proxy";
	case HTTPStatusCode::unused_306:
		return "unused";
	case HTTPStatusCode::TemporaryRedirect_307:
		return "Temporary Redirect";
	case HTTPStatusCode::PermanentRedirect_308:
		return "Permanent Redirect";
	case HTTPStatusCode::BadRequest_400:
		return "Bad Request";
	case HTTPStatusCode::Unauthorized_401:
		return "Unauthorized";
	case HTTPStatusCode::PaymentRequired_402:
		return "Payment Required";
	case HTTPStatusCode::Forbidden_403:
		return "Forbidden";
	case HTTPStatusCode::NotFound_404:
		return "Not Found";
	case HTTPStatusCode::MethodNotAllowed_405:
		return "Method Not Allowed";
	case HTTPStatusCode::NotAcceptable_406:
		return "Not Acceptable";
	case HTTPStatusCode::ProxyAuthenticationRequired_407:
		return "Proxy Authentication Required";
	case HTTPStatusCode::RequestTimeout_408:
		return "Request Timeout";
	case HTTPStatusCode::Conflict_409:
		return "Conflict";
	case HTTPStatusCode::Gone_410:
		return "Gone";
	case HTTPStatusCode::LengthRequired_411:
		return "Length Required";
	case HTTPStatusCode::PreconditionFailed_412:
		return "Precondition Failed";
	case HTTPStatusCode::PayloadTooLarge_413:
		return "Payload Too Large";
	case HTTPStatusCode::UriTooLong_414:
		return "URI Too Long";
	case HTTPStatusCode::UnsupportedMediaType_415:
		return "Unsupported Media Type";
	case HTTPStatusCode::RangeNotSatisfiable_416:
		return "Range Not Satisfiable";
	case HTTPStatusCode::ExpectationFailed_417:
		return "Expectation Failed";
	case HTTPStatusCode::ImATeapot_418:
		return "I'm a teapot";
	case HTTPStatusCode::MisdirectedRequest_421:
		return "Misdirected Request";
	case HTTPStatusCode::UnprocessableContent_422:
		return "Unprocessable Content";
	case HTTPStatusCode::Locked_423:
		return "Locked";
	case HTTPStatusCode::FailedDependency_424:
		return "Failed Dependency";
	case HTTPStatusCode::TooEarly_425:
		return "Too Early";
	case HTTPStatusCode::UpgradeRequired_426:
		return "Upgrade Required";
	case HTTPStatusCode::PreconditionRequired_428:
		return "Precondition Required";
	case HTTPStatusCode::TooManyRequests_429:
		return "Too Many Requests";
	case HTTPStatusCode::RequestHeaderFieldsTooLarge_431:
		return "Request Header Fields Too Large";
	case HTTPStatusCode::UnavailableForLegalReasons_451:
		return "Unavailable For Legal Reasons";
	case HTTPStatusCode::NotImplemented_501:
		return "Not Implemented";
	case HTTPStatusCode::BadGateway_502:
		return "Bad Gateway";
	case HTTPStatusCode::ServiceUnavailable_503:
		return "Service Unavailable";
	case HTTPStatusCode::GatewayTimeout_504:
		return "Gateway Timeout";
	case HTTPStatusCode::HttpVersionNotSupported_505:
		return "HTTP Version Not Supported";
	case HTTPStatusCode::VariantAlsoNegotiates_506:
		return "Variant Also Negotiates";
	case HTTPStatusCode::InsufficientStorage_507:
		return "Insufficient Storage";
	case HTTPStatusCode::LoopDetected_508:
		return "Loop Detected";
	case HTTPStatusCode::NotExtended_510:
		return "Not Extended";
	case HTTPStatusCode::NetworkAuthenticationRequired_511:
		return "Network Authentication Required";

	case HTTPStatusCode::InternalServerError_500:
		return "Internal Server Error";
	default:
		return "Unknown";
	}
}

string HTTPStatusToLogString(HTTPStatusCode status) {
	switch (status) {
	case HTTPStatusCode::Continue_100:
		return "Continue_100";
	case HTTPStatusCode::SwitchingProtocol_101:
		return "SwitchingProtocol_101";
	case HTTPStatusCode::Processing_102:
		return "Processing_102";
	case HTTPStatusCode::EarlyHints_103:
		return "EarlyHints_103";
	case HTTPStatusCode::OK_200:
		return "OK_200";
	case HTTPStatusCode::Created_201:
		return "Created_201";
	case HTTPStatusCode::Accepted_202:
		return "Accepted_202";
	case HTTPStatusCode::NonAuthoritativeInformation_203:
		return "NonAuthoritativeInformation_203";
	case HTTPStatusCode::NoContent_204:
		return "NoContent_204";
	case HTTPStatusCode::ResetContent_205:
		return "ResetContent_205";
	case HTTPStatusCode::PartialContent_206:
		return "PartialContent_206";
	case HTTPStatusCode::MultiStatus_207:
		return "MultiStatus_207";
	case HTTPStatusCode::AlreadyReported_208:
		return "AlreadyReported_208";
	case HTTPStatusCode::IMUsed_226:
		return "IMUsed_226";
	case HTTPStatusCode::MultipleChoices_300:
		return "MultipleChoices_300";
	case HTTPStatusCode::MovedPermanently_301:
		return "MovedPermanently_301";
	case HTTPStatusCode::Found_302:
		return "Found_302";
	case HTTPStatusCode::SeeOther_303:
		return "SeeOther_303";
	case HTTPStatusCode::NotModified_304:
		return "NotModified_304";
	case HTTPStatusCode::UseProxy_305:
		return "UseProxy_305";
	case HTTPStatusCode::unused_306:
		return "unused_306";
	case HTTPStatusCode::TemporaryRedirect_307:
		return "TemporaryRedirect_307";
	case HTTPStatusCode::PermanentRedirect_308:
		return "PermanentRedirect_308";
	case HTTPStatusCode::BadRequest_400:
		return "BadRequest_400";
	case HTTPStatusCode::Unauthorized_401:
		return "Unauthorized_401";
	case HTTPStatusCode::PaymentRequired_402:
		return "PaymentRequired_402";
	case HTTPStatusCode::Forbidden_403:
		return "Forbidden_403";
	case HTTPStatusCode::NotFound_404:
		return "NotFound_404";
	case HTTPStatusCode::MethodNotAllowed_405:
		return "MethodNotAllowed_405";
	case HTTPStatusCode::NotAcceptable_406:
		return "NotAcceptable_406";
	case HTTPStatusCode::ProxyAuthenticationRequired_407:
		return "ProxyAuthenticationRequired_407";
	case HTTPStatusCode::RequestTimeout_408:
		return "RequestTimeout_408";
	case HTTPStatusCode::Conflict_409:
		return "Conflict_409";
	case HTTPStatusCode::Gone_410:
		return "Gone_410";
	case HTTPStatusCode::LengthRequired_411:
		return "LengthRequired_411";
	case HTTPStatusCode::PreconditionFailed_412:
		return "PreconditionFailed_412";
	case HTTPStatusCode::PayloadTooLarge_413:
		return "PayloadTooLarge_413";
	case HTTPStatusCode::UriTooLong_414:
		return "UriTooLong_414";
	case HTTPStatusCode::UnsupportedMediaType_415:
		return "UnsupportedMediaType_415";
	case HTTPStatusCode::RangeNotSatisfiable_416:
		return "RangeNotSatisfiable_416";
	case HTTPStatusCode::ExpectationFailed_417:
		return "ExpectationFailed_417";
	case HTTPStatusCode::ImATeapot_418:
		return "ImATeapot_418";
	case HTTPStatusCode::MisdirectedRequest_421:
		return "MisdirectedRequest_421";
	case HTTPStatusCode::UnprocessableContent_422:
		return "UnprocessableContent_422";
	case HTTPStatusCode::Locked_423:
		return "Locked_423";
	case HTTPStatusCode::FailedDependency_424:
		return "FailedDependency_424";
	case HTTPStatusCode::TooEarly_425:
		return "TooEarly_425";
	case HTTPStatusCode::UpgradeRequired_426:
		return "UpgradeRequired_426";
	case HTTPStatusCode::PreconditionRequired_428:
		return "PreconditionRequired_428";
	case HTTPStatusCode::TooManyRequests_429:
		return "TooManyRequests_429";
	case HTTPStatusCode::RequestHeaderFieldsTooLarge_431:
		return "RequestHeaderFieldsTooLarge_431";
	case HTTPStatusCode::UnavailableForLegalReasons_451:
		return "UnavailableForLegalReasons_451";
	case HTTPStatusCode::InternalServerError_500:
		return "InternalServerError_500";
	case HTTPStatusCode::NotImplemented_501:
		return "NotImplemented_501";
	case HTTPStatusCode::BadGateway_502:
		return "BadGateway_502";
	case HTTPStatusCode::ServiceUnavailable_503:
		return "ServiceUnavailable_503";
	case HTTPStatusCode::GatewayTimeout_504:
		return "GatewayTimeout_504";
	case HTTPStatusCode::HttpVersionNotSupported_505:
		return "HttpVersionNotSupported_505";
	case HTTPStatusCode::VariantAlsoNegotiates_506:
		return "VariantAlsoNegotiates_506";
	case HTTPStatusCode::InsufficientStorage_507:
		return "InsufficientStorage_507";
	case HTTPStatusCode::LoopDetected_508:
		return "LoopDetected_508";
	case HTTPStatusCode::NotExtended_510:
		return "NotExtended_510";
	case HTTPStatusCode::NetworkAuthenticationRequired_511:
		return "NetworkAuthenticationRequired_511";
	default:
		return std::to_string(static_cast<uint16_t>(status));
	}
}

} // namespace httpfs_stable
} // namespace duckdb
