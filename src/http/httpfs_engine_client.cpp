#include "compat/compat.hpp"
#include "http/httpfs_engine_client.hpp"

#include "http/http_request_session.hpp"
#include "http/httpfs_client.hpp"

namespace duckdb {
inline namespace httpfs_stable {

namespace {

cxx::HttpRequestError ConvertRequestError(HTTPRequestErrorType type) {
	switch (type) {
	case HTTPRequestErrorType::TIMEOUT:
		return cxx::HttpRequestError::TIMEOUT;
	case HTTPRequestErrorType::CONNECT:
		return cxx::HttpRequestError::CONNECT;
	case HTTPRequestErrorType::TLS:
		return cxx::HttpRequestError::TLS;
	case HTTPRequestErrorType::TRANSPORT:
		return cxx::HttpRequestError::TRANSPORT;
	default:
		return cxx::HttpRequestError::UNKNOWN;
	}
}

//! Fills the engine's response from httpfs's: the status and headers once, then
//! the body
class ResponseWriter {
public:
	explicit ResponseWriter(cxx::HttpClient::Response &response_p) : response(response_p) {
	}

	void Start(const HTTPResponse &result) {
		if (started) {
			return;
		}
		started = true;
		response.SetStatus(static_cast<int32_t>(result.status), result.reason);
		for (auto &header : result.headers) {
			response.AddHeader(header.first, header.second);
		}
	}

	bool Write(const_data_ptr_t data, idx_t length) {
		streamed = true;
		return response.WriteBody(std::string_view(const_char_ptr_cast(data), length));
	}

	void Finish(const HTTPResponse &result, const string &buffer_out) {
		if (result.HasRequestError()) {
			auto &error = result.GetRequestError();
			response.SetError(ConvertRequestError(error.GetType()), error.GetMessage());
			return;
		}
		Start(result);
		if (streamed) {
			return;
		}
		auto &body = buffer_out.empty() ? result.body : buffer_out;
		if (!body.empty()) {
			response.WriteBody(body);
		}
	}

private:
	cxx::HttpClient::Response &response;
	bool started = false;
	bool streamed = false;
};

//! Sends one attempt with a client of httpfs's pool: the engine retries and
//! logs around it
unique_ptr<HTTPResponse> SendOnce(HTTPFSUtil &util, optional_ptr<FileOpener> opener, BaseRequest &request) {
	shared_ptr<HTTPTransportPool> pool;
	if (opener) {
		pool = opener->context.GetObjectCache().GetOrCreate<HTTPTransportPool>(
		    "httpfs", "transport_pool", [](idx_t &) { return make_shared_ptr<HTTPTransportPool>(); });
	}
	auto client = pool ? pool->Take(request) : nullptr;
	if (client) {
		client->Initialize(request.params);
	} else {
		client = util.InitializeClient(request.params, request.proto_host_port);
	}
	auto result = client->Request(request);
	if (pool && result && !result->HasRequestError() &&
	    util.GetTransportReusePolicy() != HTTPTransportReusePolicy::EPHEMERAL) {
		pool->Return(std::move(client));
	}
	if (!result) {
		throw IOException("The HTTP client returned no response for '%s'", request.url);
	}
	return result;
}

class HTTPFSEngineClient final : public cxx::HttpClient {
public:
	void InitializeParams(cxx::Context *context, std::string_view url, Params &params) override {
		if (!context) {
			return;
		}
		FileOpener opener(*context);
		FileOpenerInfo info {OpenFileInfo(string(url))};
		auto &util = HTTPFSUtil::GetHTTPUtil(&opener);
		auto settings = HTTPFSUtil::InitializeRawParameters(util, &opener, &info);
		params.SetRetries(settings->retries, settings->retry_wait_ms, MaxValue<float>(settings->retry_backoff, 1));
		params.SetKeepAlive(settings->keep_alive);
		if (settings->override_verify_ssl) {
			params.SetVerifyCertificate(settings->verify_ssl);
		}
	}

	void Send(cxx::Context *context, const Request &request, Response &response) override {
		unique_ptr<FileOpener> opener;
		if (context) {
			opener = make_uniq<FileOpener>(*context);
		}
		auto url = string(request.GetUrl());
		FileOpenerInfo info {OpenFileInfo(url)};
		auto &util = HTTPFSUtil::GetHTTPUtil(opener.get());
		auto initialized = util.InitializeParameters(opener.get(), &info);
		auto &params = initialized->Cast<HTTPFSParams>();
		// the engine decided these for the request, after the settings
		params.retries = 0;
		params.keep_alive = request.GetKeepAlive();
		params.follow_location = request.GetFollowLocation();
		auto verify = request.GetVerifyCertificate();
		if (verify) {
			params.override_verify_ssl = true;
			params.verify_ssl = *verify;
		}
		params.RefreshTransportReuseDomain();

		HTTPHeaders headers;
		for (auto &header : request.GetHeaders()) {
			headers.Append(string(header.first), string(header.second));
		}
		auto body = request.GetBody();
		auto body_data = const_data_ptr_cast(body.data());
		ResponseWriter writer(response);
		unique_ptr<HTTPResponse> result;
		string buffer_out;
		switch (request.GetMethod()) {
		case cxx::HttpMethod::HTTP_GET: {
			GetRequestInfo get(
			    url, headers, params,
			    [&](const HTTPResponse &head) {
				    writer.Start(head);
				    return true;
			    },
			    [&](const_data_ptr_t data, idx_t length) { return writer.Write(data, length); });
			result = SendOnce(util, opener.get(), get);
			break;
		}
		case cxx::HttpMethod::HTTP_POST: {
			PostRequestInfo post(url, headers, params, body_data, body.size());
			result = SendOnce(util, opener.get(), post);
			buffer_out = std::move(post.buffer_out);
			break;
		}
		case cxx::HttpMethod::HTTP_PUT: {
			PutRequestInfo put(url, headers, params, body_data, body.size(), string(request.GetContentType()));
			result = SendOnce(util, opener.get(), put);
			break;
		}
		case cxx::HttpMethod::HTTP_PATCH: {
			PatchRequestInfo patch(url, headers, params, body_data, body.size(), string(request.GetContentType()));
			result = SendOnce(util, opener.get(), patch);
			break;
		}
		case cxx::HttpMethod::HTTP_HEAD: {
			HeadRequestInfo head(url, headers, params);
			result = SendOnce(util, opener.get(), head);
			break;
		}
		case cxx::HttpMethod::HTTP_DELETE: {
			DeleteRequestInfo del(url, headers, params);
			result = SendOnce(util, opener.get(), del);
			break;
		}
		case cxx::HttpMethod::HTTP_OPTIONS: {
			OptionsRequestInfo options(url, headers, params);
			result = SendOnce(util, opener.get(), options);
			break;
		}
		default:
			throw NotImplementedException("httpfs does not send this HTTP method");
		}
		writer.Finish(*result, buffer_out);
	}
};

} // namespace

std::unique_ptr<cxx::HttpClient> CreateHTTPFSEngineClient() {
	return std::unique_ptr<cxx::HttpClient>(new HTTPFSEngineClient());
}

} // namespace httpfs_stable
} // namespace duckdb
