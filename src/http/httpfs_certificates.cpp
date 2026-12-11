#include "compat/compat.hpp"
#include "http/httpfs_client.hpp"
#include "compat/state.hpp"

namespace duckdb {
inline namespace httpfs_stable {

// we statically compile in the TLS library, which means the cert file location of the build machine is the
// place it would look. But not every distro has this file in the same location, so we search a
// number of common locations and use the first one we find.
static constexpr const char *CERT_FILE_LOCATIONS[] = {
    // Arch, Debian-based, Gentoo
    "/etc/ssl/certs/ca-certificates.crt",
    // RedHat 7 based
    "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    // Redhat 6 based
    "/etc/pki/tls/certs/ca-bundle.crt",
    // OpenSUSE
    "/etc/ssl/ca-bundle.pem",
    // Alpine
    "/etc/ssl/cert.pem"};

bool HTTPFSUtil::IsSecureConnection(const string &proto_host_port) {
	return StringUtil::StartsWith(StringUtil::Lower(proto_host_port), "https://");
}

static shared_ptr<const string> ReadCertificateBundle(cxx::FileSystem &fs, const string &path) {
	auto handle = fs.OpenFile(path, {cxx::FileFlags::READ});
	auto size = NumericCast<idx_t>(handle.Size());
	auto bundle = make_shared_ptr<string>();
	bundle->resize(size);
	idx_t read = 0;
	while (read < size) {
		auto chunk = handle.ReadAt(&(*bundle)[read], size - read, read);
		if (chunk == 0) {
			break;
		}
		read += chunk;
	}
	bundle->resize(read);
	return bundle;
}

//! The bundles a connection has read
struct CertificateCache : public SharedState {
	mutex lock;
	unordered_map<string, shared_ptr<const string>> bundles;
};

shared_ptr<const string> HTTPFSUtil::ResolveCertificateBundle(cxx::Context &context, const string &ca_cert_file) {
	auto cache = SharedContextState<CertificateCache>::Get(context, "httpfs_certificates",
	                                                       [] { return make_shared_ptr<CertificateCache>(); });
	auto &certificate_lock = cache->lock;
	auto &certificate_bundles = cache->bundles;
	{
		lock_guard<mutex> guard(certificate_lock);
		auto entry = certificate_bundles.find(ca_cert_file);
		if (entry != certificate_bundles.end()) {
			return entry->second;
		}
	}
	auto fs = context.GetFileSystem();
	shared_ptr<const string> bundle;
	if (!ca_cert_file.empty()) {
		bundle = ReadCertificateBundle(fs, ca_cert_file);
	} else {
		// a location the configuration does not allow is skipped; it only becomes an error when none is left
		vector<string> refused;
		for (auto location : CERT_FILE_LOCATIONS) {
			bool exists;
			try {
				exists = fs.Exists(location);
			} catch (cxx::PermissionException &) {
				refused.push_back(location);
				continue;
			}
			if (exists) {
				bundle = ReadCertificateBundle(fs, location);
				break;
			}
		}
		if (!bundle && !refused.empty()) {
			throw PermissionException("Cannot read a CA certificate bundle: file system access is restricted by "
			                          "configuration. Add one of %s to allowed_paths, point ca_cert_file at an allowed "
			                          "file, or disable server certificate verification",
			                          StringUtil::Join(refused, ", "));
		}
	}
	lock_guard<mutex> guard(certificate_lock);
	certificate_bundles[ca_cert_file] = bundle;
	return bundle;
}

} // namespace httpfs_stable
} // namespace duckdb
