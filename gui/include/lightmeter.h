// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LIGHTMETER_H
#define CHIAKI_LIGHTMETER_H

#include <libplacebo/shaders/custom.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

// What is drawn over the picture to show its brightness
enum class PictureAnalysis
{
	Off = 0,
	Heatmap = 1,   // Colours the picture by brightness
	Highlights = 2 // Marks what is brighter than SDR white, and what nears 1000 nits
};

// The picture's brightness in nits, as the console sent it and before any tone mapping
struct LightLevels
{
	uint64_t measurements = 0;
	bool hdr = false;
	double peak = 0;
	double average = 0;
	// How much of the picture is brighter than SDR white
	double above_percent = 0;
	// The highest peak and average since the last reset
	double max_cll = 0;
	double max_fall = 0;
	double marker = 0;
	// Since the last reset: the largest shares of a picture brighter than and close to SDR white, and for how long
	double most_above_percent = 0;
	double most_near_white_percent = 0;
	double seconds = 0;

	// An HDR stream whose bright areas all stop at SDR white, as when the console isn't in HDR itself
	bool SdrBrightness() const { return hdr && seconds >= 20 && most_above_percent < 0.05 && most_near_white_percent >= 1; }
};

// The peak an HDR stream without HDR metadata is tone mapped for, as the macOS app does. libplacebo would take
// 10000 nits, which dims a picture made for much less. A common peak is assumed and raised to the brightest level
// that lasts about two seconds; it only rises while the stream lasts, so the picture doesn't pump.
class ContentPeak
{
	public:
		static constexpr double assumed_nits = 1000;
		static constexpr std::chrono::milliseconds span{500};
		static constexpr size_t spans = 4;

		void Note(double peak_nits, std::chrono::steady_clock::time_point now)
		{
			if(span_start == std::chrono::steady_clock::time_point{})
				span_start = now;
			else if(now - span_start >= span)
			{
				recent[count++ % spans] = span_top;
				span_start = now;
				span_top = 0;
				// Each of the last spans reached it, so one bright frame doesn't count
				if(count >= spans)
					measured = std::max(measured, *std::min_element(recent.begin(), recent.end()));
			}
			span_top = std::max(span_top, peak_nits);
		}
		double Nits() const { return std::max(assumed_nits, measured); }
		bool Measured() const { return measured > assumed_nits; }
		void Reset() { *this = {}; }

	private:
		std::chrono::steady_clock::time_point span_start;
		double span_top = 0;
		std::array<double, spans> recent = {};
		size_t count = 0;
		double measured = 0;
};

// Measures the stream's brightness on the GPU as libplacebo renders it. Belongs to the render thread.
class LightMeter
{
	public:
		struct Request
		{
			bool measure = false;
			PictureAnalysis analysis = PictureAnalysis::Off;
			// Where the marker is, from 0 to 1 across and down the picture
			float marker_x = 0.5f;
			float marker_y = 0.5f;
		};

		LightMeter();
		LightMeter(const LightMeter &) = delete;
		LightMeter &operator=(const LightMeter &) = delete;

		// The hook to render with, or null when nothing is asked for. Valid until the next call.
		const pl_hook *Hook(pl_gpu gpu, const Request &request);
		const LightLevels &Levels() const { return levels; }
		void Reset();
		// Has to run before the GPU goes away
		void Destroy(pl_gpu gpu);

	private:
		struct Slot
		{
			pl_buf buffer = nullptr;
			bool pending = false;
			bool hdr = false;
			// Measured for a picture that is gone
			bool stale = false;
		};

		static pl_hook_res Run(void *priv, const pl_hook_params *params);
		void Collect(pl_gpu gpu);
		void Measure(const pl_hook_params &params);
		pl_hook_res Draw(const pl_hook_params &params);

		pl_hook hook = {};
		Request request;
		LightLevels levels;
		std::chrono::steady_clock::time_point first_measured;
		// A frame's measurement is read once the GPU is done with it, so rendering never waits
		std::array<Slot, 4> measured_slots;
};

#endif // CHIAKI_LIGHTMETER_H
