#include "compat/compat.hpp"
#include "http/http_request_session.hpp"

#include "http/http_state.hpp"

namespace duckdb {
inline namespace httpfs_stable {

static HTTPFSParams FinalizeSnapshotParams(const HTTPFSParams &params) {
	auto result = params;
	result.RefreshTransportReuseDomain();
	return result;
}

HTTPRequestSnapshot::HTTPRequestSnapshot(const HTTPFSParams &params, HTTPRequestSnapshotType type_p)
    : type(type_p), params(FinalizeSnapshotParams(params)) {
}

HTTPRequestSnapshot::~HTTPRequestSnapshot() = default;

HTTPSessionRequest HTTPRequestSnapshot::CreateRequest(HTTPHeaders headers) const {
	auto request_params = make_uniq<HTTPFSParams>(params);
	HTTPConfiguredHeaders configured_headers {std::move(request_params->user_agent),
	                                          std::move(request_params->extra_headers)};
	request_params->user_agent.clear();
	request_params->extra_headers.clear();
	if (!configured_headers.user_agent.empty()) {
		// Use the configured User-Agent only if the request has none.
		// An entry in extra_headers takes precedence over both.
		headers.InsertIfAbsent("User-Agent", configured_headers.user_agent);
	}
	for (const auto &header : configured_headers.extra_headers) {
		headers.Set(header.first, header.second);
	}
	return {std::move(headers), std::move(request_params), std::move(configured_headers)};
}

HTTPRequestSession::HTTPRequestSession(shared_ptr<const HTTPRequestSnapshot> snapshot_p,
                                       shared_ptr<HTTPTransportPool> pool_p)
    : current_snapshot(std::move(snapshot_p)), pool(std::move(pool_p)) {
	D_ASSERT(current_snapshot);
}

shared_ptr<HTTPRequestSession> HTTPRequestSession::Create(optional_ptr<FileOpener> opener,
                                                          optional_ptr<FileOpenerInfo> info) {
	auto &http_util = HTTPFSUtil::GetHTTPUtil(opener);
	auto params = http_util.InitializeParameters(opener, info);
	auto snapshot = make_shared_ptr<HTTPRequestSnapshot>(params->Cast<HTTPFSParams>());
	shared_ptr<HTTPTransportPool> pool;
	if (opener) {
		pool = opener->context.GetObjectCache().GetOrCreate<HTTPTransportPool>(
		    "httpfs", "transport_pool", [](idx_t &) { return make_shared_ptr<HTTPTransportPool>(); });
	} else {
		pool = make_shared_ptr<HTTPTransportPool>();
	}
	return make_shared_ptr<HTTPRequestSession>(std::move(snapshot), std::move(pool));
}

CapturedHTTPRequestSnapshot HTTPRequestSession::Capture() const {
	annotated_lock_guard<annotated_mutex> guard(lock);
	return {current_snapshot};
}

HTTPRequestSnapshotPublication HTTPRequestSession::TryPublish(const shared_ptr<const HTTPRequestSnapshot> &expected,
                                                              shared_ptr<const HTTPRequestSnapshot> replacement) {
	D_ASSERT(replacement);
	annotated_lock_guard<annotated_mutex> guard(lock);
	if (current_snapshot != expected) {
		return {{current_snapshot}, false};
	}
	current_snapshot = std::move(replacement);
	return {{current_snapshot}, true};
}

unique_ptr<HTTPClient> HTTPTransportPool::Take(const BaseRequest &request) {
	lock_guard<mutex> guard(lock);
	for (idx_t i = 0; i < idle_clients.size(); i++) {
		auto &client = idle_clients[i];
		if (client->GetBaseUrl() == request.proto_host_port && client->CanReuse(request.params)) {
			auto result = std::move(client);
			idle_clients.erase(idle_clients.begin() + static_cast<int64_t>(i));
			return result;
		}
	}
	return nullptr;
}

void HTTPTransportPool::Return(unique_ptr<HTTPClient> client) {
	lock_guard<mutex> guard(lock);
	if (idle_clients.size() < MAX_IDLE_CLIENTS) {
		idle_clients.push_back(std::move(client));
	}
}

void HTTPTransportPool::Clear() noexcept {
	lock_guard<mutex> guard(lock);
	idle_clients.clear();
}

unique_ptr<HTTPResponse> HTTPRequestSession::Request(BaseRequest &request) {
	auto client = pool->Take(request);
	if (client) {
		// a reused client is configured for the request it serves now, as a new one is
		client->Initialize(request.params);
	}
	auto response = request.params.http_util.Request(request, client);
	if (client && response && !response->HasRequestError() &&
	    request.params.http_util.GetTransportReusePolicy() != HTTPTransportReusePolicy::EPHEMERAL) {
		pool->Return(std::move(client));
	}
	return response;
}

void HTTPRequestSession::InvalidateConnections() noexcept {
	pool->Clear();
}

} // namespace httpfs_stable
} // namespace duckdb
