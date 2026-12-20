// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LIGHTMETER_H
#define CHIAKI_LIGHTMETER_H

#include <libplacebo/shaders/custom.h>

#include <array>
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
		// A frame's measurement is read once the GPU is done with it, so rendering never waits
		std::array<Slot, 4> slots;
};

#endif // CHIAKI_LIGHTMETER_H
