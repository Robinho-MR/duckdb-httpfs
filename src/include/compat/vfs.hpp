#pragma once

#include "compat/common.hpp"
#include "compat/exception.hpp"
#include "compat/file_opener.hpp"

namespace duckdb {
inline namespace httpfs_stable {

enum class FileCompressionType : uint8_t { AUTO_DETECT = 0, UNCOMPRESSED = 1 };

enum class FileType : uint8_t { FILE_TYPE_INVALID = 0, FILE_TYPE_REGULAR = 1, FILE_TYPE_DIR = 2 };

enum class FileWriteMode : uint8_t { WRITE_RANDOM, WRITE_SEQUENTIAL, CONCURRENT_SEQUENTIAL };

//! The flags a file is opened with
class FileOpenFlags {
public:
	FileOpenFlags() = default;
	explicit FileOpenFlags(const vector<cxx::FileFlags> &list) {
		for (auto flag : list) {
			switch (flag) {
			case cxx::FileFlags::READ:
				read = true;
				break;
			case cxx::FileFlags::WRITE:
				write = true;
				break;
			case cxx::FileFlags::FILE_CREATE:
				create = true;
				break;
			case cxx::FileFlags::FILE_CREATE_NEW:
				create = true;
				overwrite = true;
				break;
			case cxx::FileFlags::APPEND:
				append = true;
				break;
			case cxx::FileFlags::NULL_IF_NOT_EXISTS:
				null_if_not_exists = true;
				break;
			default:
				break;
			}
		}
	}

	static FileOpenFlags ForReading() {
		FileOpenFlags result;
		result.read = true;
		return result;
	}

	bool OpenForReading() const {
		return read;
	}
	bool OpenForWriting() const {
		return write;
	}
	bool OpenForAppending() const {
		return append;
	}
	bool CreateFileIfNotExists() const {
		return create;
	}
	bool OverwriteExistingFile() const {
		return overwrite;
	}
	bool ReturnNullIfNotExists() const {
		return null_if_not_exists;
	}
	FileCompressionType Compression() const {
		return FileCompressionType::UNCOMPRESSED;
	}

private:
	bool read = false;
	bool write = false;
	bool create = false;
	bool overwrite = false;
	bool append = false;
	bool null_if_not_exists = false;
};

struct FileMetadata {
	int64_t file_size = 0;
	timestamp_t last_modification_time = timestamp_t(0);
	FileType file_type = FileType::FILE_TYPE_INVALID;
	optional<timestamp_t> cache_valid_until;
	string version_tag;
};

struct NetworkThroughputEstimate {
	double latency_seconds = 0;
	double bandwidth_bytes_per_s = 0;
};

class BaseFileSystem;

class FileHandle : public cxx::VirtualFile {
public:
	FileHandle(BaseFileSystem &fs, string path_p, FileOpenFlags = FileOpenFlags())
	    : file_system(fs), path(std::move(path_p)) {
	}
	~FileHandle() override = default;

	template <class T>
	T &Cast() {
		return static_cast<T &>(*this);
	}
	template <class T>
	const T &Cast() const {
		return static_cast<const T &>(*this);
	}

	virtual void Close() {
	}
	const string &GetPath() const {
		return path;
	}

public:
	BaseFileSystem &file_system;
	string path;
	shared_ptr<Logger> logger;
};

//! The operations a file system of the extension implements; the virtual file system adaptor calls them
//! The matches of a glob, produced batch by batch
class GlobIterator {
public:
	virtual ~GlobIterator() = default;
	//! Adds the next batch of matches to `batch`; returns whether another batch may follow
	virtual bool Next(vector<OpenFileInfo> &batch, FileOpener *opener) = 0;
};

//! A glob that resolved everything at once
class EagerGlobIterator final : public GlobIterator {
public:
	explicit EagerGlobIterator(vector<OpenFileInfo> files_p) : files(std::move(files_p)) {
	}

	bool Next(vector<OpenFileInfo> &batch, FileOpener *) override {
		batch = std::move(files);
		files.clear();
		return false;
	}

private:
	vector<OpenFileInfo> files;
};

class BaseFileSystem {
public:
	virtual ~BaseFileSystem() = default;

	template <class T>
	T &Cast() {
		return static_cast<T &>(*this);
	}

	unique_ptr<FileHandle> OpenFile(const OpenFileInfo &file, FileOpenFlags flags,
	                                optional_ptr<FileOpener> opener = nullptr) {
		return OpenFileExtended(file, flags, opener);
	}
	unique_ptr<FileHandle> OpenFile(const string &path, FileOpenFlags flags,
	                                optional_ptr<FileOpener> opener = nullptr) {
		return OpenFileExtended(OpenFileInfo(path), flags, opener);
	}

	virtual unique_ptr<FileHandle> OpenFileExtended(const OpenFileInfo &file, FileOpenFlags flags,
	                                                optional_ptr<FileOpener> opener) = 0;
	virtual vector<OpenFileInfo> Glob(const string &path, FileOpener *opener = nullptr) = 0;
	//! Resolves a glob batch by batch, as far as the caller reads
	virtual unique_ptr<GlobIterator> GlobLazily(const string &path, FileOpener *opener = nullptr) {
		return make_uniq<EagerGlobIterator>(Glob(path, opener));
	}

	virtual void Read(FileHandle &handle, void *buffer, int64_t nr_bytes, idx_t location) = 0;
	virtual int64_t Read(FileHandle &handle, void *buffer, int64_t nr_bytes) = 0;
	virtual void Write(FileHandle &handle, void *buffer, int64_t nr_bytes, idx_t location) = 0;
	virtual int64_t Write(FileHandle &handle, void *buffer, int64_t nr_bytes) = 0;
	virtual void FileSync(FileHandle &handle) = 0;
	virtual int64_t GetFileSize(FileHandle &handle) = 0;
	virtual timestamp_t GetLastModifiedTime(FileHandle &handle) = 0;
	virtual string GetVersionTag(FileHandle &handle) = 0;
	virtual optional<timestamp_t> GetCacheValidUntil(FileHandle &handle) = 0;
	virtual FileMetadata Stats(FileHandle &handle) = 0;
	virtual bool FileExists(const string &filename, optional_ptr<FileOpener> opener = nullptr) = 0;
	virtual void Seek(FileHandle &handle, idx_t location) = 0;
	virtual idx_t SeekPosition(FileHandle &handle) = 0;
	virtual bool CanHandleFile(const string &fpath) = 0;
	virtual bool CanSeek() = 0;
	virtual bool OnDiskFile(FileHandle &handle) = 0;
	virtual bool TryGetNetworkThroughput(FileHandle &handle, NetworkThroughputEstimate &result) = 0;
	virtual bool IsPipe(const string &filename, optional_ptr<FileOpener> opener = nullptr) = 0;
	virtual string GetName() const = 0;
	virtual string PathSeparator(const string &path) = 0;

	string JoinPath(const string &a, const string &b) {
		return a + PathSeparator(a) + b;
	}

	virtual void RemoveFile(const string &filename, optional_ptr<FileOpener> opener = nullptr) {
		throw NotImplementedException("%s: RemoveFile is not implemented!", GetName());
	}
	virtual void RemoveFiles(const vector<string> &filenames, optional_ptr<FileOpener> opener = nullptr) {
		for (auto &filename : filenames) {
			RemoveFile(filename, opener);
		}
	}
	virtual void RemoveDirectory(const string &directory, optional_ptr<FileOpener> opener = nullptr) {
		throw NotImplementedException("%s: RemoveDirectory is not implemented!", GetName());
	}
	virtual bool DirectoryExists(const string &directory, optional_ptr<FileOpener> opener = nullptr) {
		return false;
	}
	virtual void AbortFileWrite(FileHandle &handle) {
		handle.Close();
	}
	virtual FileWriteMode GetWriteMode(FileHandle &) {
		return FileWriteMode::WRITE_RANDOM;
	}
	//! Lists the entries directly inside a directory; false when listing is not supported
	virtual bool ListFiles(const string &directory,
	                       const std::function<void(OpenFileInfo &info, bool is_dir)> &callback,
	                       optional_ptr<FileOpener> opener) {
		return false;
	}
};

} // namespace httpfs_stable
} // namespace duckdb
