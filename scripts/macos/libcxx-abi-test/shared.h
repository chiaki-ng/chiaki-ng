// What goes between the program, with LLVM's C++ library, and the library, with the one in macOS
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#define SIZES(...) sizeof(__VA_ARGS__), alignof(__VA_ARGS__)
#define LAYOUT_TABLE { \
	SIZES(std::string), SIZES(std::wstring), SIZES(std::u16string), SIZES(std::string_view), SIZES(std::vector<int>), SIZES(std::vector<bool>), \
	SIZES(std::deque<int>), SIZES(std::list<int>), SIZES(std::map<int, int>), SIZES(std::set<int>), SIZES(std::unordered_map<int, int>), \
	SIZES(std::function<void()>), SIZES(std::shared_ptr<int>), SIZES(std::weak_ptr<int>), SIZES(std::unique_ptr<int>), \
	SIZES(std::unique_ptr<int, void (*)(int *)>), SIZES(std::optional<std::string>), SIZES(std::variant<int, std::string>), \
	SIZES(std::pair<char, long>), SIZES(std::tuple<char, long, char>), SIZES(std::mutex), SIZES(std::recursive_mutex), \
	SIZES(std::shared_mutex), SIZES(std::condition_variable), SIZES(std::thread), SIZES(std::future<void>), SIZES(std::promise<int>), \
	SIZES(std::exception_ptr), SIZES(std::error_code), SIZES(std::system_error), SIZES(std::filesystem::path), SIZES(std::atomic<long>), \
	SIZES(std::atomic_flag), SIZES(std::once_flag), SIZES(std::chrono::nanoseconds), SIZES(std::chrono::system_clock::time_point) }

struct Everything {
	std::string small = "short";
	std::string large = "long enough to be kept outside of the string object itself, on the heap";
	std::u16string wide = u"wide";
	std::vector<std::string> list{"one", "two", "a third that does not fit into the string object itself"};
	std::map<std::string, int> map{{"a", 1}, {"b", 2}};
	std::unordered_map<std::string, int> hash{{"x", 10}, {"y", 20}};
	std::deque<int> queue{1, 2, 3};
	std::optional<std::string> maybe = "maybe";
	std::variant<int, std::string> either = std::string("either");
	std::shared_ptr<std::string> shared = std::make_shared<std::string>("shared");
	std::filesystem::path path = "/folder/file.txt";
	bool operator==(const Everything &other) const
	{
		return small == other.small && large == other.large && wide == other.wide && list == other.list && map == other.map
			&& hash.size() == other.hash.size() && hash.at("x") == other.hash.at("x") && hash.at("y") == other.hash.at("y")
			&& queue == other.queue && maybe == other.maybe && either == other.either && *shared == *other.shared && path == other.path;
	}
};

#define FROM_LIBRARY __attribute__((visibility("default")))

FROM_LIBRARY std::vector<std::size_t> library_layouts();
FROM_LIBRARY Everything library_makes();
FROM_LIBRARY bool library_accepts(const Everything &given);
// Grows and frees what the program allocated
FROM_LIBRARY void library_changes(Everything &given);
FROM_LIBRARY void library_takes(Everything &&given);
FROM_LIBRARY int library_calls(std::function<int(std::string)> callback);
FROM_LIBRARY std::function<int(int)> library_callback();
FROM_LIBRARY void library_throws(int kind);
// Lets an exception of the program through its own frames, and catches it as std::exception
FROM_LIBRARY std::string library_catches(const std::function<void()> &throwing);
FROM_LIBRARY void library_passes(const std::function<void()> &throwing);
FROM_LIBRARY std::exception_ptr library_keeps(const std::function<void()> &throwing);
FROM_LIBRARY std::string library_opens(std::exception_ptr given);
// QThread::create() hands a future over like this
FROM_LIBRARY void library_waits(std::future<void> &&future);
FROM_LIBRARY std::future<int> library_future();
