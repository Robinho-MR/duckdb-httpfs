#include "crypto_provider.hpp"

#include "compat/exception.hpp"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace duckdb {
inline namespace httpfs_stable {

namespace {

using cxx::CryptoCipher;
using cxx::CryptoMode;

const EVP_CIPHER *GetCipher(CryptoCipher cipher, idx_t key_length) {
	switch (cipher) {
	case CryptoCipher::AES_GCM:
		switch (key_length) {
		case 16:
			return EVP_aes_128_gcm();
		case 24:
			return EVP_aes_192_gcm();
		case 32:
			return EVP_aes_256_gcm();
		default:
			throw InternalException("Invalid AES key length for GCM");
		}
	case CryptoCipher::AES_CTR:
		switch (key_length) {
		case 16:
			return EVP_aes_128_ctr();
		case 24:
			return EVP_aes_192_ctr();
		case 32:
			return EVP_aes_256_ctr();
		default:
			throw InternalException("Invalid AES key length for CTR");
		}
	}
	throw InternalException("Invalid Encryption/Decryption Cipher");
}

class OpenSSLCipher : public cxx::CryptoProvider::Cipher {
public:
	OpenSSLCipher(CryptoCipher cipher_p, CryptoMode mode_p, const uint8_t *key, idx_t key_length)
	    : cipher(cipher_p), mode(mode_p), context(EVP_CIPHER_CTX_new()) {
		if (!context) {
			throw InternalException("OpenSSL AES failed with initializing context");
		}
		auto evp_cipher = GetCipher(cipher, key_length);
		auto init = mode == CryptoMode::ENCRYPT ? EVP_EncryptInit_ex(context, evp_cipher, nullptr, nullptr, nullptr)
		                                        : EVP_DecryptInit_ex(context, evp_cipher, nullptr, nullptr, nullptr);
		if (init != 1) {
			EVP_CIPHER_CTX_free(context);
			throw InternalException("EVP_CipherInit_ex failed to set cipher");
		}
		key_data.assign(key, key + key_length);
	}

	~OpenSSLCipher() override {
		EVP_CIPHER_CTX_free(context);
	}

	void Init(const uint8_t *iv, idx_t iv_length, const uint8_t *aad, idx_t aad_length) override {
		if (cipher == CryptoCipher::AES_GCM &&
		    EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv_length), nullptr) != 1) {
			throw InternalException("EVP_CIPHER_CTX_ctrl failed to set GCM iv len");
		}
		auto init = mode == CryptoMode::ENCRYPT ? EVP_EncryptInit_ex(context, nullptr, nullptr, key_data.data(), iv)
		                                        : EVP_DecryptInit_ex(context, nullptr, nullptr, key_data.data(), iv);
		if (init != 1) {
			throw InternalException("EVP_CipherInit_ex failed to set iv/key");
		}
		if (aad_length > 0) {
			int len;
			if (!EVP_DecryptUpdate(context, nullptr, &len, aad, static_cast<int>(aad_length))) {
				throw InternalException("Setting Additional Authenticated Data  failed");
			}
		}
	}

	idx_t Update(const uint8_t *in, idx_t in_length, uint8_t *out, idx_t out_capacity) override {
		int output_length = 0;
		auto ok = mode == CryptoMode::ENCRYPT
		              ? EVP_EncryptUpdate(context, out, &output_length, in, static_cast<int>(in_length))
		              : EVP_DecryptUpdate(context, out, &output_length, in, static_cast<int>(in_length));
		if (ok != 1) {
			throw InternalException(mode == CryptoMode::ENCRYPT ? "EncryptUpdate failed" : "DecryptUpdate failed");
		}
		auto result_length = static_cast<idx_t>(output_length);
		if (result_length > out_capacity || result_length != in_length) {
			throw InternalException("AES GCM failed, in- and output lengths differ");
		}
		return result_length;
	}

	void Finalize(uint8_t *tag, idx_t tag_length) override {
		uint8_t final_block[EVP_MAX_BLOCK_LENGTH];
		int output_length = 0;
		if (mode == CryptoMode::ENCRYPT) {
			if (EVP_EncryptFinal_ex(context, final_block, &output_length) != 1) {
				throw InternalException("EncryptFinal failed");
			}
			if (cipher == CryptoCipher::AES_GCM &&
			    EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag_length), tag) != 1) {
				throw InternalException("Calculating the tag failed");
			}
			return;
		}
		if (cipher == CryptoCipher::AES_GCM &&
		    !EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_TAG, static_cast<int>(tag_length), tag)) {
			throw InternalException("Finalizing tag failed");
		}
		if (EVP_DecryptFinal_ex(context, final_block, &output_length) <= 0) {
			throw InvalidInputException("Computed AES tag differs from read AES tag, are you using the right key?");
		}
	}

private:
	CryptoCipher cipher;
	CryptoMode mode;
	EVP_CIPHER_CTX *context;
	vector<uint8_t> key_data;
};

class OpenSSLCryptoProvider : public cxx::CryptoProvider {
public:
	std::unique_ptr<Cipher> CreateCipher(CryptoCipher cipher, CryptoMode mode, const uint8_t *key,
	                                     idx_t key_length) override {
		return std::unique_ptr<Cipher>(new OpenSSLCipher(cipher, mode, key, key_length));
	}

	void RandomBytes(uint8_t *out, idx_t length) override {
		if (RAND_bytes(out, static_cast<int>(length)) != 1) {
			throw InternalException("Failed to generate random data from RAND_bytes");
		}
	}
};

} // namespace

std::unique_ptr<cxx::CryptoProvider> CreateOpenSSLCryptoProvider() {
	return std::unique_ptr<cxx::CryptoProvider>(new OpenSSLCryptoProvider());
}

} // namespace httpfs_stable
} // namespace duckdb
