#include "shared.h"

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

static void check(bool right, const char *what)
{
	if(!right) {
		std::fprintf(stderr, "The C++ libraries don't go together: %s\n", what);
		std::exit(1);
	}
}

struct Own : std::runtime_error {
	using std::runtime_error::runtime_error;
};

int main()
{
	const std::vector<std::size_t> mine LAYOUT_TABLE;
	check(library_layouts() == mine, "the sizes of standard types");

	Everything made = library_makes();
	check(made == Everything(), "objects of the library read in the program");
	check(library_accepts(Everything()), "objects of the program read in the library");
	library_changes(made);
	check(made.small.size() == 205 && made.large == "now short" && made.list.size() == 4 && made.map.at("c") == 3 && made.hash.at("key 99") == 99
		&& made.queue.back() == 7 && !made.maybe && std::get<int>(made.either) == 5 && *made.shared == "replaced", "objects changed by the library");
	library_takes(std::move(made));

	check(library_calls([](std::string given) { return int(given.size()); }) == 50, "a function object called by the library");
	check(library_callback()(1) == 1 + int(std::strlen("kept by a function object, too long to be inside of it")), "a function object of the library");

	int caught = 0;
	try { library_throws(0); } catch(const std::runtime_error &e) { caught += !std::strcmp(e.what(), "from the library"); }
	try { library_throws(1); } catch(const std::exception &) { caught++; }
	try { library_throws(2); } catch(const std::bad_alloc &) { caught++; }
	try { library_throws(3); } catch(int value) { caught += value == 3; }
	check(caught == 4, "exceptions of the library");
	check(library_catches([] { throw Own("own"); }) == "own", "exceptions of the program caught in the library");
	bool passed = false;
	try { library_passes([] { throw Own("own"); }); } catch(const Own &) { passed = true; }
	check(passed, "exceptions of the program going through the library");
	try { std::rethrow_exception(library_keeps([] { throw Own("kept"); })); } catch(const Own &e) { passed = !std::strcmp(e.what(), "kept"); }
	check(passed, "an exception kept by the library");
	check(library_opens(std::make_exception_ptr(std::runtime_error("made"))) == "made", "an exception kept by the program");

	bool ran = false;
	library_waits(std::async(std::launch::deferred, [&ran] { ran = true; }));
	check(ran, "a deferred future run by the library");
	library_waits(std::async(std::launch::async, [] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); }));
	check(library_future().get() == 42, "a future of the library");

	// The reason for all this: macOS has it only from 13.3 on
	char text[32];
	const auto written = std::to_chars(text, text + sizeof(text), 0.1);
	check(std::string_view(text, written.ptr - text) == "0.1", "std::to_chars of a double");
	return 0;
}
