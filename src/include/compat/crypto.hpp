#pragma once

#include "compat/exception.hpp"
#include "compat/string_util.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! The hashes the S3 request signing needs, backed by OpenSSL
typedef unsigned char hash_bytes[32];
typedef unsigned char hash_str[64];

//! Stand-in for the engine's encryption utility, which the extension no longer replaces
class EncryptionUtil {
public:
	static EncryptionUtil &Get() {
		static EncryptionUtil instance;
		return instance;
	}
};

void sha256(EncryptionUtil &encryption_util, const_data_ptr_t in, idx_t in_len, hash_bytes &out);
void hmac256(EncryptionUtil &encryption_util, const std::string &message, const_data_ptr_t secret, idx_t secret_len,
             hash_bytes &out);
void hmac256(EncryptionUtil &encryption_util, const std::string &message, hash_bytes secret, hash_bytes &out);
void hex256(hash_bytes &in, hash_str &out);

class MD5Context {
public:
	static constexpr idx_t MD5_HASH_LENGTH_BINARY = 16;

	void Add(const string &data);
	void Finish(data_t *out_digest);

private:
	string buffer;
};

struct Base64 {
	static string Encode(const_data_ptr_t data, idx_t size);
	static string Decode(const string &text);
};

} // namespace httpfs_stable
} // namespace duckdb
