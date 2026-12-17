#include "compat/compat.hpp"
#include "hffs.hpp"
#include "httpfs_vfs.hpp"
#include "s3/s3fs.hpp"

namespace duckdb {
inline namespace httpfs_stable {

namespace {

//! The file system of the extension a virtual file system dispatches to
struct FileSystemRef {
	shared_ptr<HTTPFileSystem> fs;
};

HTTPFileSystem &FileSystemOf(cxx::VirtualFileSystem::Info &info) {
	return *info.GetUserData<FileSystemRef>().fs;
}

FileHandle &HandleOf(cxx::VirtualFile &file) {
	return file.As<FileHandle>();
}

//! The context of an operation: the client's, or else that of the database instance. Never null.
cxx::Context &OperationContext(cxx::VirtualFileSystem::Info &info) {
	auto context = info.TryGetContext();
	if (!context) {
		throw cxx::InternalException("a virtual file system operation without a context");
	}
	return *context;
}

//! Runs one operation of a client: gives the file system the client's settings and secrets, and hands the log
//! entries the operation recorded to the engine at its end
class OperationScope {
public:
	//! What an operation does without the context of a client
	enum class Without { DATABASE_CONTEXT, NOTHING, ACCESS_CHECK_ONLY };

	explicit OperationScope(cxx::VirtualFileSystem::Info &info, Without without = Without::DATABASE_CONTEXT) {
		auto &context = OperationContext(info);
		if (context.GetScope() != cxx::ContextScope::CONNECTION && without != Without::DATABASE_CONTEXT) {
			if (without == Without::ACCESS_CHECK_ONLY) {
				// a file's last requests may name paths only the configuration of the database can judge
				auto *context_ptr = &context;
				access_check = [context_ptr](const string &path) {
					return context_ptr->GetFileSystem().CanAccess(path);
				};
				access = make_uniq<ActiveAccessCheck::Scope>(access_check);
			}
			return;
		}
		opener = make_uniq<FileOpener>(context);
		active = make_uniq<ActiveOpener::Scope>(*opener);
	}
	~OperationScope() {
		if (!opener) {
			return;
		}
		try {
			opener->GetLogger()->Flush(opener->context);
			if (file_logger) {
				file_logger->Flush(opener->context);
			}
		} catch (...) { // NOLINT: nothing to do about a log that cannot be written
		}
	}

	FileOpener &GetOpener() {
		return *opener;
	}

	//! The requests of a file log to the logger it was opened with: hand those entries over with the operation's
	void FlushFileLog(const FileHandle &handle) {
		file_logger = handle.logger;
	}

private:
	unique_ptr<FileOpener> opener;
	unique_ptr<ActiveOpener::Scope> active;
	ActiveAccessCheck::Check access_check;
	unique_ptr<ActiveAccessCheck::Scope> access;
	shared_ptr<Logger> file_logger;
};

string ReadText(const cxx::Value &value) {
	return Value::FromCxx(value).ToString();
}

//! What the engine knows about a file, as the hints the file system opens it with
shared_ptr<ExtendedOpenFileInfo> ReadHints(const cxx::FileMetadataView &metadata) {
	auto result = make_shared_ptr<ExtendedOpenFileInfo>();
	auto size = metadata.GetSize();
	if (size) {
		result->options["file_size"] = std::to_string(*size);
	}
	auto last_modified = metadata.GetLastModified();
	if (last_modified) {
		result->options["last_modified"] = std::to_string(last_modified->micros);
	}
	auto version_tag = metadata.GetVersionTag();
	if (version_tag) {
		result->options["etag"] = *version_tag;
	}
	for (const char *name : {"s3_region", "s3_version_id", "gcs_generation", "secret", "force_full_download"}) {
		auto value = metadata.GetValue(name);
		if (value && !value->IsNull()) {
			result->options[name] = ReadText(*value);
		}
	}
	return result;
}

//! The hints of a listed file, as what the engine remembers about the entry
void WriteHints(cxx::FileMetadata &metadata, const OpenFileInfo &file, cxx::Factory &factory) {
	if (!file.extended_info) {
		return;
	}
	for (auto &option : file.extended_info->options) {
		if (option.first == "file_size") {
			metadata.SetSize(std::stoull(option.second));
		} else if (option.first == "last_modified") {
			metadata.SetLastModified(cxx::timestamp_t {std::stoll(option.second)});
		} else if (option.first == "etag") {
			metadata.SetVersionTag(option.second);
		} else {
			metadata.SetValue(option.first, cxx::Value::Create(factory, cxx::varchar_t(option.second.c_str())));
		}
	}
}

void WriteStat(cxx::FileMetadata &metadata, const FileMetadata &stat) {
	metadata.SetType(cxx::FileType::REGULAR);
	if (stat.file_size >= 0) {
		metadata.SetSize(static_cast<idx_t>(stat.file_size));
	}
	if (stat.last_modification_time.value != 0) {
		metadata.SetLastModified(cxx::timestamp_t {stat.last_modification_time.value});
	}
	if (!stat.version_tag.empty()) {
		metadata.SetVersionTag(stat.version_tag);
	}
}

unique_ptr<cxx::VirtualFile> OpenCallback(cxx::VirtualFileSystem::OpenInput &input) {
	auto &fs = FileSystemOf(input);
	OperationScope scope(input);
	OpenFileInfo file {string(input.GetPath())};
	file.extended_info = ReadHints(input.GetMetadata());
	FileOpenFlags flags(input.GetFlags());
	unique_ptr<FileHandle> handle;
	try {
		handle = fs.OpenFile(file, flags, &scope.GetOpener());
	} catch (HTTPException &ex) {
		// open cannot see whether the caller wants no file rather than an error: the engine decides on FILE_NOT_FOUND
		if (ex.GetStatusCode() == 404) {
			throw FileNotFoundException("%s", ex.what());
		}
		throw;
	}
	if (!handle) {
		throw FileNotFoundException("Unable to open \"%s\": the file does not exist", file.path);
	}
	if (flags.OpenForWriting()) {
		input.SetSeekable(false);
	}
	return unique_ptr<cxx::VirtualFile>(std::move(handle));
}

std::optional<cxx::FileMetadata> StatCallback(cxx::VirtualFileSystem::Info &info, std::string_view path_view) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	string path(path_view);
	auto metadata = cxx::FileMetadata::Create();
	if (!path.empty() && path.back() == '/' && fs.DirectoryExists(path, &scope.GetOpener())) {
		metadata.SetType(cxx::FileType::DIRECTORY);
		return metadata;
	}
	try {
		auto handle = fs.OpenFile(path, FileOpenFlags::ForReading(), &scope.GetOpener());
		if (!handle) {
			return std::nullopt;
		}
		WriteStat(metadata, fs.Stats(*handle));
	} catch (std::exception &) {
		return std::nullopt;
	}
	return metadata;
}

cxx::FileListing ListCallback(cxx::VirtualFileSystem::Info &info, std::string_view path) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	auto listing = cxx::FileListing::Create();
	auto &factory = scope.GetOpener().context.GetFactory();
	fs.ListFiles(
	    string(path),
	    [&](OpenFileInfo &file, bool is_directory) {
		    auto type = is_directory ? cxx::FileType::DIRECTORY : cxx::FileType::REGULAR;
		    auto metadata = cxx::FileMetadata::Create();
		    metadata.SetType(type);
		    WriteHints(metadata, file, factory);
		    listing.AddEntry(file.path, type, metadata.AsView());
	    },
	    &scope.GetOpener());
	return listing;
}

cxx::FileListing GlobCallback(cxx::VirtualFileSystem::Info &info, std::string_view pattern) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	auto listing = cxx::FileListing::Create();
	auto &factory = scope.GetOpener().context.GetFactory();
	for (auto &file : fs.Glob(string(pattern), &scope.GetOpener())) {
		auto metadata = cxx::FileMetadata::Create();
		metadata.SetType(cxx::FileType::REGULAR);
		WriteHints(metadata, file, factory);
		listing.AddEntry(file.path, cxx::FileType::REGULAR, metadata.AsView());
	}
	return listing;
}

//! The matches of a glob, listed as far as the query reads them
class LazyGlob final : public cxx::VirtualFileSystem::GlobListing {
public:
	explicit LazyGlob(unique_ptr<GlobIterator> iterator_p) : iterator(std::move(iterator_p)) {
	}

	bool Next(cxx::VirtualFileSystem::Info &info, cxx::FileListing &batch) override {
		OperationScope scope(info);
		auto &factory = scope.GetOpener().context.GetFactory();
		vector<OpenFileInfo> files;
		auto has_more = iterator->Next(files, &scope.GetOpener());
		for (auto &file : files) {
			auto metadata = cxx::FileMetadata::Create();
			metadata.SetType(cxx::FileType::REGULAR);
			WriteHints(metadata, file, factory);
			batch.AddEntry(file.path, cxx::FileType::REGULAR, metadata.AsView());
		}
		return has_more;
	}

private:
	unique_ptr<GlobIterator> iterator;
};

std::unique_ptr<cxx::VirtualFileSystem::GlobListing> LazyGlobCallback(cxx::VirtualFileSystem::Info &info,
                                                                      std::string_view pattern) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	return std::unique_ptr<cxx::VirtualFileSystem::GlobListing>(
	    new LazyGlob(fs.GlobLazily(string(pattern), &scope.GetOpener())));
}

void RemoveFileCallback(cxx::VirtualFileSystem::Info &info, std::string_view path) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	fs.RemoveFile(string(path), &scope.GetOpener());
}

void RemoveDirectoryCallback(cxx::VirtualFileSystem::Info &info, std::string_view path) {
	auto &fs = FileSystemOf(info);
	OperationScope scope(info);
	fs.RemoveDirectory(string(path), &scope.GetOpener());
}

//! An object store has no directories to create
void CreateDirectoryCallback(cxx::VirtualFileSystem::Info &, std::string_view) {
}

bool ClaimCallback(cxx::VirtualFileSystem::Info &info, std::string_view path) {
	auto &fs = FileSystemOf(info);
	string path_string(path);
	if (S3UrlScheme::TryMatch(path_string)) {
		return true;
	}
	if (path_string.find("://") == string::npos) {
		return false;
	}
	// a scheme of no built-in store can only be an alias: read them to refresh what the claim goes by
	FileOpener opener(OperationContext(info));
	S3UrlScheme::GetAliasPrefixes(&opener);
	return fs.CanHandleFile(path_string);
}

idx_t FileReadAtCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file, void *buffer, idx_t size,
                         idx_t location) {
	OperationScope scope(info, OperationScope::Without::NOTHING);
	auto &handle = HandleOf(file);
	scope.FlushFileLog(handle);
	auto &fs = FileSystemOf(info);
	auto length = NumericCast<idx_t>(fs.GetFileSize(handle));
	if (location >= length) {
		return 0;
	}
	size = MinValue<idx_t>(size, length - location);
	fs.Read(handle, buffer, NumericCast<int64_t>(size), location);
	return size;
}

idx_t FileWriteAtCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file, const void *buffer, idx_t size,
                          idx_t location) {
	OperationScope scope(info, OperationScope::Without::ACCESS_CHECK_ONLY);
	scope.FlushFileLog(HandleOf(file));
	FileSystemOf(info).Write(HandleOf(file), const_cast<void *>(buffer), NumericCast<int64_t>(size), location);
	return size;
}

cxx::FileMetadata FileStatCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file) {
	OperationScope scope(info, OperationScope::Without::NOTHING);
	auto metadata = cxx::FileMetadata::Create();
	WriteStat(metadata, FileSystemOf(info).Stats(HandleOf(file)));
	return metadata;
}

void FileSyncCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file) {
	OperationScope scope(info, OperationScope::Without::NOTHING);
	FileSystemOf(info).FileSync(HandleOf(file));
}

void FileCloseCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file) {
	// closing an upload sends its last requests
	OperationScope scope(info, OperationScope::Without::ACCESS_CHECK_ONLY);
	HandleOf(file).Close();
}

void FileAbortCallback(cxx::VirtualFileSystem::Info &info, cxx::VirtualFile &file) {
	OperationScope scope(info, OperationScope::Without::ACCESS_CHECK_ONLY);
	FileSystemOf(info).AbortFileWrite(HandleOf(file));
}

void RegisterFileSystem(cxx::Extension &extension, const char *name, shared_ptr<HTTPFileSystem> fs,
                        std::initializer_list<const char *> prefixes, bool claim, bool writable) {
	cxx::VirtualFileSystem vfs;
	vfs.SetName(name);
	for (auto prefix : prefixes) {
		vfs.AddPrefix(prefix);
	}
	if (claim) {
		vfs.SetClaimCallback(ClaimCallback);
	}
	vfs.SetUserData<FileSystemRef>(FileSystemRef {std::move(fs)})
	    .SetFileOpenCallback(OpenCallback)
	    .SetStatCallback(StatCallback)
	    .SetListCallback(ListCallback)
	    .SetLazyGlobCallback(LazyGlobCallback)
	    .SetFileReadAtCallback(FileReadAtCallback)
	    .SetFileStatCallback(FileStatCallback)
	    .SetFileSyncCallback(FileSyncCallback)
	    .SetFileCloseCallback(FileCloseCallback);
	if (writable) {
		vfs.SetFileWriteAtCallback(FileWriteAtCallback)
		    .SetFileAbortCallback(FileAbortCallback)
		    .SetRemoveFileCallback(RemoveFileCallback)
		    .SetRemoveDirectoryCallback(RemoveDirectoryCallback)
		    .SetCreateDirectoryCallback(CreateDirectoryCallback);
	}
	vfs.Register(extension);
}

} // namespace

void RegisterFileSystems(cxx::Extension &extension) {
	RegisterFileSystem(extension, "HTTPFileSystem", make_shared_ptr<HTTPFileSystem>(), {"http://", "https://"}, false,
	                   false);
	RegisterFileSystem(extension, "HuggingFaceFileSystem", make_shared_ptr<HuggingFaceFileSystem>(), {"hf://"}, false,
	                   false);
	RegisterFileSystem(extension, "S3FileSystem", make_shared_ptr<S3FileSystem>(),
	                   {"s3://", "s3a://", "s3n://", "gcs://", "gs://", "r2://"}, true, true);
}

} // namespace httpfs_stable
} // namespace duckdb
