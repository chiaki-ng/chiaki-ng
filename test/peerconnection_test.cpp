// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Two connections of the library behind party voice chat talk to each other, over this computer's loopback
// address only: shows that the libraries it was built from go together and with the app's OpenSSL.
// Without Qt, so that it can be built for a set of libraries alone.

#include <libchiaking/platform/default.hpp>
#include <libchiaking/platform/webrtc/provider.hpp>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace pf = libchiaking::platform;
using namespace std::chrono_literals;

#define CHECK(condition) \
	do { \
		if(!(condition)) \
		{ \
			std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); \
			return 1; \
		} \
	} while(false)

static bool Before(std::chrono::steady_clock::time_point deadline)
{
	return std::chrono::steady_clock::now() < deadline;
}

template <class Wanted>
static std::optional<Wanted> WaitFor(pf::PeerConnection &connection, bool (*fits)(const Wanted &) = nullptr)
{
	const auto deadline = std::chrono::steady_clock::now() + 20s;
	while(Before(deadline))
	{
		auto event = connection.next_event({}, 50ms);
		if(!event)
			return {};
		if(!*event)
			continue;
		if(auto *wanted = std::get_if<Wanted>(&**event); wanted && (!fits || fits(*wanted)))
			return std::move(*wanted);
	}
	return {};
}

// Leaves one way to reach the other side: the loopback address
static std::string OverLoopback(const std::string &sdp)
{
	std::istringstream lines(sdp);
	std::string result;
	std::string last_port;
	for(std::string line; std::getline(lines, line);)
	{
		if(!line.starts_with("a=candidate:"))
		{
			result += line + "\n";
			continue;
		}
		std::istringstream words(line);
		std::string foundation, component, transport, priority, address, port, rest;
		words >> foundation >> component >> transport >> priority >> address >> port;
		std::getline(words, rest);
		if(address.find(':') != std::string::npos || port == last_port || rest.find("typ host") == std::string::npos)
			continue;
		last_port = port;
		result += foundation + " " + component + " " + transport + " " + priority + " 127.0.0.1 " + port + rest + "\n";
	}
	return result;
}

int main()
{
	pf::DefaultThreadingProvider threading;
	pf::SteadyClock clock;
	const auto provider = pf::make_peer_connection_provider(threading, clock);
	CHECK(provider);
	auto offering = provider->open({.media_name = "a"});
	auto answering = provider->open({.media_name = "b"});
	CHECK(offering && answering);
	auto &offerer = **offering;
	auto &answerer = **answering;

	const auto line = offerer.offer({.payload_type = 96, .clock_rate = 48000, .channel_label = "voice"});
	CHECK(line);
	const auto offer = WaitFor<pf::PeerOfferReady>(offerer);
	CHECK(offer);
	const std::string offered = OverLoopback(offer->sdp);
	CHECK(offered.find(" 127.0.0.1 ") != std::string::npos);
	CHECK(answerer.answer(offered));
	const auto answer = WaitFor<pf::PeerAnswerReady>(answerer);
	CHECK(answer);
	CHECK(offerer.accept_answer(OverLoopback(answer->sdp)));
	CHECK(WaitFor<pf::PeerStateChanged>(offerer, [](const auto &changed) { return changed.state == pf::PeerConnectionState::connected; }));

	const auto channel = WaitFor<pf::PeerChannelOpened>(offerer);
	CHECK(channel);
	const std::string hello = "hello";
	const std::vector<std::byte> text(reinterpret_cast<const std::byte *>(hello.data()), reinterpret_cast<const std::byte *>(hello.data()) + hello.size());
	CHECK(offerer.send_message(channel->stream, text, false));
	const auto message = WaitFor<pf::PeerChannelMessage>(answerer);
	CHECK(message && message->data == text);

	// The first packets can be lost while the other side still sets up its keys
	std::optional<pf::PeerMediaPacket> heard;
	const auto deadline = std::chrono::steady_clock::now() + 20s;
	for(uint32_t timestamp = 960; !heard && Before(deadline); timestamp += 960)
	{
		static_cast<void>(offerer.send_audio(line->mid, text, timestamp, 0x7f));
		auto event = answerer.next_event({}, 20ms);
		CHECK(event);
		if(*event)
		{
			if(auto *packet = std::get_if<pf::PeerMediaPacket>(&**event))
				heard = std::move(*packet);
		}
	}
	CHECK(heard && heard->payload == text && heard->ssrc == line->ssrc);
	std::puts("Two connections talked to each other");
	return 0;
}
