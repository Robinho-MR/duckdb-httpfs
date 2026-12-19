#pragma once

#include "compat/compat.hpp"

#include <ostream>

namespace duckdb {
inline namespace httpfs_stable {

//! Owned bytes
class AllocatedData {
public:
	AllocatedData() = default;
	explicit AllocatedData(idx_t size) {
		if (size > 0) {
			buffer.reset(static_cast<data_ptr_t>(std::malloc(size)));
			if (!buffer) {
				throw OutOfMemoryException("Failed to allocate %llu bytes", size);
			}
		}
	}
	AllocatedData(AllocatedData &&other) noexcept = default;
	AllocatedData &operator=(AllocatedData &&other) noexcept = default;

	data_ptr_t get() const { // NOLINT: mimic std style
		return buffer.get();
	}
	void Reset() {
		buffer.reset();
	}

private:
	struct Free {
		void operator()(uint8_t *ptr) const {
			std::free(ptr);
		}
	};
	unique_ptr<uint8_t, Free> buffer;
};

class Allocator {
public:
	static Allocator &DefaultAllocator() {
		static Allocator instance;
		return instance;
	}
	AllocatedData Allocate(idx_t size) {
		return AllocatedData(size);
	}
};

//! State that is shared between the connection that owns it and the requests that outlive a single callback.
//! Implemented by classes that want to hear about the end of a query or contribute to a profile.
class SharedState {
public:
	virtual ~SharedState() = default;
	virtual void QueryEnd() {
	}
	virtual void WriteProfilingInformation(std::ostream &) {
	}
};

//! Registers a shared state on a connection
template <class T>
class SharedContextState : public cxx::ContextState {
public:
	explicit SharedContextState(shared_ptr<T> value_p) : value(std::move(value_p)) {
	}

	void OnQueryEnd(cxx::Context &, std::optional<std::string_view>) override {
		value->QueryEnd();
	}
	void OnProfile(ProfileWriter &writer) override {
		std::ostringstream stream;
		value->WriteProfilingInformation(stream);
		auto text = stream.str();
		if (!text.empty()) {
			writer.Write(text);
		}
	}

	//! The state of the context, created with `create` when there is none. The context of the database instance holds
	//! no states: it gets a fresh one each time.
	template <class CREATE>
	static shared_ptr<T> Get(cxx::Context &context, const char *key, CREATE &&create) {
		if (context.GetScope() != cxx::ContextScope::CONNECTION) {
			return create();
		}
		auto &holder = context.GetOrCreateState<SharedContextState<T>>(
		    key, [&](cxx::Context &) { return new SharedContextState<T>(create()); });
		return holder.value;
	}

private:
	shared_ptr<T> value;
};

} // namespace httpfs_stable
} // namespace duckdb
