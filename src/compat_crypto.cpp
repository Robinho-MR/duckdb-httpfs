#include "compat/crypto.hpp"

#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace duckdb {
inline namespace httpfs_stable {

void sha256(EncryptionUtil &, const_data_ptr_t in, idx_t in_len, hash_bytes &out) {
	unsigned int out_len = 0;
	if (!EVP_Digest(in, in_len, out, &out_len, EVP_sha256(), nullptr) || out_len != sizeof(hash_bytes)) {
		throw InternalException("OpenSSL failed to compute SHA256");
	}
}

void hmac256(EncryptionUtil &, const std::string &message, const_data_ptr_t secret, idx_t secret_len, hash_bytes &out) {
	unsigned int out_len = 0;
	if (!HMAC(EVP_sha256(), secret, static_cast<int>(secret_len), const_data_ptr_cast(message.data()), message.size(),
	          out, &out_len) ||
	    out_len != sizeof(hash_bytes)) {
		throw InternalException("OpenSSL failed to compute HMAC-SHA256");
	}
}

void hmac256(EncryptionUtil &encryption_util, const std::string &message, hash_bytes secret, hash_bytes &out) {
	hmac256(encryption_util, message, const_data_ptr_cast(secret), sizeof(hash_bytes), out);
}

void hex256(hash_bytes &in, hash_str &out) {
	static const char *HEX = "0123456789abcdef";
	for (idx_t i = 0; i < sizeof(hash_bytes); i++) {
		out[i * 2] = static_cast<unsigned char>(HEX[in[i] >> 4]);
		out[i * 2 + 1] = static_cast<unsigned char>(HEX[in[i] & 0xf]);
	}
}

void MD5Context::Add(const string &data) {
	buffer += data;
}

void MD5Context::Finish(data_t *out_digest) {
	unsigned int out_len = 0;
	if (!EVP_Digest(buffer.data(), buffer.size(), out_digest, &out_len, EVP_md5(), nullptr) ||
	    out_len != MD5_HASH_LENGTH_BINARY) {
		throw InternalException("OpenSSL failed to compute MD5");
	}
}

string Base64::Encode(const_data_ptr_t data, idx_t size) {
	string result(4 * ((size + 2) / 3), '\0');
	auto written = EVP_EncodeBlock(data_ptr_cast(&result[0]), data, static_cast<int>(size));
	result.resize(static_cast<idx_t>(written));
	return result;
}

string Base64::Decode(const string &text) {
	string result(text.size() / 4 * 3 + 3, '\0');
	auto written =
	    EVP_DecodeBlock(data_ptr_cast(&result[0]), const_data_ptr_cast(text.data()), static_cast<int>(text.size()));
	if (written < 0) {
		throw InvalidInputException("Invalid base64 input");
	}
	idx_t padding = 0;
	for (idx_t i = text.size(); i > 0 && text[i - 1] == '='; i--) {
		padding++;
	}
	result.resize(static_cast<idx_t>(written) - padding);
	return result;
}

} // namespace httpfs_stable
} // namespace duckdb
