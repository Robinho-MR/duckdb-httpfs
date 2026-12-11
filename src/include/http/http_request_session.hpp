#pragma once

#include "compat/compat.hpp"

#include "http/httpfs_client.hpp"
#include "http/core/http_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

class HTTPRequestSession;
class HTTPState;
class Logger;

enum class HTTPRequestSnapshotType : uint8_t { HTTP, S3 };

struct HTTPConfiguredHeaders {
	string user_agent;
	unordered_map<string, string> extra_headers;
};

struct HTTPSessionRequest {
	HTTPHeaders headers;
	unique_ptr<HTTPFSParams> params;
	HTTPConfiguredHeaders configured_headers;
};

struct HTTPRequestSnapshot {
	explicit HTTPRequestSnapshot(const HTTPFSParams &params,
	                             HTTPRequestSnapshotType type_p = HTTPRequestSnapshotType::HTTP);
	virtual ~HTTPRequestSnapshot();

public:
	HTTPSessionRequest CreateRequest(HTTPHeaders headers = {}) const;
	const HTTPFSParams &Params() const {
		return params;
	}

	template <class TARGET>
	TARGET &Cast() {
		if (type != TARGET::TYPE) {
			throw InternalException("Failed to cast HTTP request snapshot - snapshot type mismatch");
		}
		return reinterpret_cast<TARGET &>(*this);
	}

	template <class TARGET>
	const TARGET &Cast() const {
		if (type != TARGET::TYPE) {
			throw InternalException("Failed to cast HTTP request snapshot - snapshot type mismatch");
		}
		return reinterpret_cast<const TARGET &>(*this);
	}

public:
	static constexpr HTTPRequestSnapshotType TYPE = HTTPRequestSnapshotType::HTTP;
	const HTTPRequestSnapshotType type;

private:
	const HTTPFSParams params;
};

struct CapturedHTTPRequestSnapshot {
	shared_ptr<const HTTPRequestSnapshot> snapshot;
};

struct HTTPRequestSnapshotPublication {
	CapturedHTTPRequestSnapshot current;
	bool published;
};

//! The clients that finished a request and can serve the next one to the same origin, shared by every session of a
//! database
class HTTPTransportPool {
public:
	unique_ptr<HTTPClient> Take(const BaseRequest &request);
	void Return(unique_ptr<HTTPClient> client);
	void Clear() noexcept;

private:
	static constexpr idx_t MAX_IDLE_CLIENTS = 64;

	mutex lock;
	vector<unique_ptr<HTTPClient>> idle_clients;
};

class HTTPRequestSession {
public:
	HTTPRequestSession(shared_ptr<const HTTPRequestSnapshot> snapshot_p, shared_ptr<HTTPTransportPool> pool_p);

public:
	static shared_ptr<HTTPRequestSession> Create(optional_ptr<FileOpener> opener, optional_ptr<FileOpenerInfo> info);

public:
	CapturedHTTPRequestSnapshot Capture() const DUCKDB_EXCLUDES(lock);
	HTTPRequestSnapshotPublication TryPublish(const shared_ptr<const HTTPRequestSnapshot> &expected,
	                                          shared_ptr<const HTTPRequestSnapshot> replacement) DUCKDB_EXCLUDES(lock);
	unique_ptr<HTTPResponse> Request(BaseRequest &request);
	void InvalidateConnections() noexcept;

private:
	mutable annotated_mutex lock;
	shared_ptr<const HTTPRequestSnapshot> current_snapshot DUCKDB_GUARDED_BY(lock);
	shared_ptr<HTTPTransportPool> pool;
};

} // namespace httpfs_stable
} // namespace duckdb
