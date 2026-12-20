#include "shared.h"

#include <stdexcept>

std::vector<std::size_t> library_layouts() { return LAYOUT_TABLE; }
Everything library_makes() { return {}; }
bool library_accepts(const Everything &given) { return given == Everything(); }

void library_changes(Everything &given)
{
	given.small.append(200, 'x');
	given.large = "now short";
	given.list.emplace_back("a fourth that does not fit into the string object itself");
	given.map["c"] = 3;
	for(int i = 0; i < 100; i++)
		given.hash["key " + std::to_string(i)] = i;
	given.queue.insert(given.queue.end(), 2000, 7);
	given.maybe.reset();
	given.either = 5;
	given.shared = std::make_shared<std::string>("replaced");
}

void library_takes(Everything &&given) { const Everything taken = std::move(given); }
int library_calls(std::function<int(std::string)> callback) { return callback("an argument that the library allocates on the heap"); }

std::function<int(int)> library_callback()
{
	return [kept = std::string("kept by a function object, too long to be inside of it")](int more) { return int(kept.size()) + more; };
}

void library_throws(int kind)
{
	if(kind == 0)
		throw std::runtime_error("from the library");
	if(kind == 1)
		throw std::logic_error("from the library");
	if(kind == 2)
		throw std::bad_alloc();
	throw 3;
}

std::string library_catches(const std::function<void()> &throwing)
{
	try {
		throwing();
	} catch(const std::exception &e) {
		return e.what();
	}
	return {};
}

void library_passes(const std::function<void()> &throwing)
{
	const std::string released_on_the_way(100, 'x');
	throwing();
}

std::exception_ptr library_keeps(const std::function<void()> &throwing)
{
	try {
		throwing();
	} catch(...) {
		return std::current_exception();
	}
	return nullptr;
}

std::string library_opens(std::exception_ptr given)
{
	try {
		std::rethrow_exception(given);
	} catch(const std::runtime_error &e) {
		return e.what();
	}
}

void library_waits(std::future<void> &&future)
{
	std::future<void> mine = std::move(future);
	mine.get();
}

std::future<int> library_future()
{
	std::promise<int> promise;
	std::future<int> future = promise.get_future();
	std::thread([promise = std::move(promise)]() mutable {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		promise.set_value(42);
	}).detach();
	return future;
}
