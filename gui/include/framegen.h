// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_FRAMEGEN_H
#define CHIAKI_FRAMEGEN_H

#include <libplacebo/dispatch.h>
#include <libplacebo/gpu.h>
#include <libplacebo/renderer.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>

struct FrameInterpolatorParams
{
	int block_size = 8;
	/** pyramid levels including full resolution; the search runs from the coarsest down to level 1 */
	int levels = 4;
	int coarse_radius = 6;
	int refine_radius = 1;
	float lambda = 8.0f;
	float consistency_sigma = 1.5f;
	float scene_cut_mad = 30.0f;
	bool subpel = true;
};

/**
 * Motion compensated frame interpolation on the GPU.
 *
 * Builds the frame shown at a time between two decoded frames, so a game rendering at 30 fps
 * inside a 60 fps stream (after its repeated frames are dropped) can be shown at the display's
 * refresh rate. The passes are described in gui/res/shaders/framegen/README.md.
 *
 * Per pair of frames: a luma pyramid of each frame (kept for the next pair), block motion search
 * in both directions, the mean match error (scene cuts). Per output frame: one pass per plane.
 * Everything stays on the GPU; the result has the planes, color and crop of the first frame.
 *
 * Not thread safe: use it from the thread that renders with the GPU.
 */
class FrameInterpolator
{
public:

	/** returns the source of a shader file (e.g. "warp.glsl"), empty if it is missing */
	using ShaderLoader = std::function<std::string(const std::string &name)>;

	FrameInterpolator(pl_log log, pl_gpu gpu, const ShaderLoader &loader, const FrameInterpolatorParams &params = FrameInterpolatorParams());
	~FrameInterpolator();
	FrameInterpolator(const FrameInterpolator &) = delete;
	FrameInterpolator &operator=(const FrameInterpolator &) = delete;

	/** false if the shaders or the needed texture formats are missing; see error() */
	bool usable() const { return usable_; }
	const std::string &error() const { return error_; }

	/**
	 * Renders the frame at time t (0 = a, 1 = b) into textures owned by the interpolator and
	 * describes it in out, which stays valid until the next call. Motion between a and b is
	 * estimated once per pair of signatures (pl_frame_mix::signatures) and reused for further t.
	 * Returns false if the frames cannot be interpolated (different sizes, no luma plane, GPU
	 * error); the caller should then show the frames as usual.
	 */
	bool interpolate(const pl_frame &a, uint64_t signature_a, const pl_frame &b, uint64_t signature_b,
		float t, pl_frame *out);

	/**
	 * Estimates the motion between a and b now, so that a later interpolate() of the same pair
	 * only warps. Lets the caller do the expensive part while showing a real frame, splitting the
	 * GPU work of a pair over two vsyncs. Returns false if the pair cannot be interpolated.
	 */
	bool prepare(const pl_frame &a, uint64_t signature_a, const pl_frame &b, uint64_t signature_b);

	/** forgets cached pyramids and motion, e.g. after a seek or a reset of the frame queue */
	void reset();

	uint64_t pairsEstimated() const { return pairs_estimated_; }
	uint64_t framesGenerated() const { return frames_generated_; }

	/**
	 * GPU time per pass (pass name and level width), for tuning. Off by default; once on, every
	 * pass runs with a pl_timer. takeGpuTimes() returns the milliseconds measured since the last
	 * call, as "pass@width=ms ..." with the total first, and starts over.
	 */
	void setTiming(bool on) { timing_ = on; }
	std::string takeGpuTimes();

private:
	static constexpr int kMaxLevels = 6;
	static constexpr int kMaxPlanes = 4;

	struct Shader
	{
		std::string header;
		std::string body;
	};

	struct Binding
	{
		const char *name;
		pl_tex tex;
		bool linear;
	};

	struct Var
	{
		enum Type { Int, Float, Vec2 } type;
		const char *name;
		int i;
		float f[2];
		static Var integer(const char *name, int v) { return { Int, name, v, { 0.0f, 0.0f } }; }
		static Var real(const char *name, float v) { return { Float, name, 0, { v, 0.0f } }; }
		static Var vec2(const char *name, float x, float y) { return { Vec2, name, 0, { x, y } }; }
	};

	struct Pyramid
	{
		uint64_t signature = 0;
		bool valid = false;
		pl_tex level[kMaxLevels] = {};
	};

	bool loadShaders(const ShaderLoader &loader);
	bool run(const char *pass, pl_tex target, std::initializer_list<Binding> textures, std::initializer_list<Var> vars);
	bool ensureTex(pl_tex *tex, int w, int h, pl_fmt fmt);
	bool prepareSize(int width, int height);
	Pyramid *pyramidFor(uint64_t signature, const Pyramid *keep);
	bool buildPyramid(Pyramid *pyramid, const struct pl_plane &luma, int component, float luma_scale);
	bool estimate(const Pyramid &a, const Pyramid &b);
	bool findLuma(const pl_frame &a, const pl_frame &b, int *plane, int *component) const;
	bool acquirePair(const pl_frame &a_in, const pl_frame &b_in, int *luma_plane, int *luma_component, pl_frame *a,
		pl_frame *b);
	void releasePair(pl_frame *a, pl_frame *b);
	bool estimatePair(const pl_frame &a, uint64_t signature_a, const pl_frame &b, uint64_t signature_b, int luma_plane,
		int luma_component);
	bool warpPlane(int index, const struct pl_plane &a, const struct pl_plane &b, float t);

	struct Timer
	{
		pl_timer timer = nullptr;
		uint64_t ns = 0;
	};
	void pollTimer(Timer &t);
	bool timing_ = false;
	std::map<std::string, Timer> timers_;

	pl_log log_ = nullptr;
	pl_gpu gpu_ = nullptr;
	pl_dispatch dispatch_ = nullptr;
	FrameInterpolatorParams params_;
	bool usable_ = false;
	std::string error_;
	std::map<std::string, Shader> shaders_;

	pl_fmt fmt_level_ = nullptr;
	pl_fmt fmt_field_ = nullptr;
	pl_fmt fmt_cost_ = nullptr;
	pl_fmt fmt_sum_ = nullptr;

	int width_ = 0;
	int height_ = 0;
	int level_w_[kMaxLevels] = {};
	int level_h_[kMaxLevels] = {};
	int cols_[kMaxLevels] = {};
	int rows_[kMaxLevels] = {};

	Pyramid pyramids_[2];
	pl_tex fields_[2][kMaxLevels] = {};
	pl_tex costs_[kMaxLevels] = {};
	pl_tex final_costs_ = nullptr;
	pl_tex flow_[2] = {};
	pl_tex stat_rows_ = nullptr;
	pl_tex stats_ = nullptr;
	pl_tex out_planes_[kMaxPlanes] = {};

	bool motion_valid_ = false;
	uint64_t motion_a_ = 0;
	uint64_t motion_b_ = 0;

	uint64_t pairs_estimated_ = 0;
	uint64_t frames_generated_ = 0;
};

#endif // CHIAKI_FRAMEGEN_H
