// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "framegen.h"

#include <cstdio>

#include <libplacebo/shaders/custom.h>

#include <algorithm>
#include <cmath>

namespace {

const char *const kPasses[] = {
	"luma", "down", "search_full_cost", "search_refine_cost", "finalize_cost", "pick", "stats_rows", "stats", "warp",
};

// candidates per block in search_refine_cost: predicted vector, 4 neighbours of the parent, zero
constexpr int kRefineCandidates = 6;
// candidates per block in finalize_cost: the median vector and 8 half-pixel offsets
constexpr int kFinalizeCandidates = 9;

int ceilDiv(int a, int b)
{
	return (a + b - 1) / b;
}

pl_fmt_caps renderCaps()
{
	return static_cast<pl_fmt_caps>(PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE);
}

/** factor from a sampled (normalized) value to 8-bit, for the bit layout of the frame */
float lumaScale(const struct pl_bit_encoding &bits)
{
	if (bits.sample_depth <= 0 || bits.color_depth <= 0 || bits.sample_depth > 32 || bits.color_depth > 32)
		return 255.0f;
	const double sample_max = std::ldexp(1.0, bits.sample_depth) - 1.0;
	const double color_max = std::ldexp(1.0, bits.color_depth) - 1.0;
	return static_cast<float>(255.0 * sample_max / color_max / std::ldexp(1.0, bits.bit_shift));
}

}

FrameInterpolator::FrameInterpolator(pl_log log, pl_gpu gpu, const ShaderLoader &loader, const FrameInterpolatorParams &params)
	: log_(log), gpu_(gpu), params_(params)
{
	params_.levels = std::clamp(params_.levels, 2, kMaxLevels);
	params_.block_size = std::clamp(params_.block_size, 2, 32);
	params_.coarse_radius = std::clamp(params_.coarse_radius, 1, 16);
	params_.refine_radius = std::clamp(params_.refine_radius, 1, 4);

	if (!gpu_) {
		error_ = "no GPU";
		return;
	}
	dispatch_ = pl_dispatch_create(log_, gpu_);
	if (!dispatch_) {
		error_ = "pl_dispatch_create failed";
		return;
	}
	if (!loadShaders(loader))
		return;

	fmt_level_ = pl_find_fmt(gpu_, PL_FMT_FLOAT, 1, 16, 0, renderCaps());
	fmt_field_ = pl_find_fmt(gpu_, PL_FMT_FLOAT, 4, 16, 0, renderCaps());
	fmt_cost_ = pl_find_fmt(gpu_, PL_FMT_FLOAT, 4, 32, 0, renderCaps());
	fmt_sum_ = pl_find_fmt(gpu_, PL_FMT_FLOAT, 1, 32, 0, renderCaps());
	if (!fmt_level_ || !fmt_field_ || !fmt_cost_ || !fmt_sum_) {
		error_ = "the GPU lacks renderable float texture formats";
		return;
	}
	usable_ = true;
}

FrameInterpolator::~FrameInterpolator()
{
	if (!gpu_)
		return;
	for (Pyramid &pyramid : pyramids_)
		for (pl_tex &tex : pyramid.level)
			pl_tex_destroy(gpu_, &tex);
	for (auto &dir : fields_)
		for (pl_tex &tex : dir)
			pl_tex_destroy(gpu_, &tex);
	for (pl_tex &tex : costs_)
		pl_tex_destroy(gpu_, &tex);
	for (pl_tex &tex : flow_)
		pl_tex_destroy(gpu_, &tex);
	for (pl_tex &tex : out_planes_)
		pl_tex_destroy(gpu_, &tex);
	pl_tex_destroy(gpu_, &final_costs_);
	pl_tex_destroy(gpu_, &stat_rows_);
	pl_tex_destroy(gpu_, &stats_);
	for (auto &entry : timers_)
		pl_timer_destroy(gpu_, &entry.second.timer);
	pl_dispatch_destroy(&dispatch_);
}

void FrameInterpolator::pollTimer(Timer &t)
{
	// results arrive once the GPU has finished, possibly several at a time
	for (uint64_t ns; t.timer && (ns = pl_timer_query(gpu_, t.timer)) != 0;)
		t.ns += ns;
}

std::string FrameInterpolator::takeGpuTimes()
{
	uint64_t total = 0;
	std::string parts;
	char buf[96];
	for (auto &entry : timers_) {
		pollTimer(entry.second);
		if (!entry.second.ns)
			continue;
		total += entry.second.ns;
		std::snprintf(buf, sizeof(buf), " %s=%.1f", entry.first.c_str(), entry.second.ns / 1e6);
		parts += buf;
		entry.second.ns = 0;
	}
	std::snprintf(buf, sizeof(buf), "total=%.1f", total / 1e6);
	return buf + parts;
}

bool FrameInterpolator::loadShaders(const ShaderLoader &loader)
{
	const std::string common = loader("common.glsl");
	if (common.empty()) {
		error_ = "shader common.glsl is missing";
		return false;
	}
	for (const char *pass : kPasses) {
		const std::string source = loader(std::string(pass) + ".glsl");
		const size_t split = source.find("//!BODY");
		if (source.empty() || split == std::string::npos) {
			error_ = std::string("shader ") + pass + ".glsl is missing or has no //!BODY";
			return false;
		}
		Shader shader;
		shader.header = common + "\n" + source.substr(0, split);
		shader.body = source.substr(split + 7);
		shaders_[pass] = std::move(shader);
	}
	return true;
}

bool FrameInterpolator::run(const char *pass, pl_tex target, std::initializer_list<Binding> textures,
	std::initializer_list<Var> vars)
{
	auto it = shaders_.find(pass);
	if (it == shaders_.end() || !target)
		return false;

	struct pl_shader_desc descs[8] = {};
	int num_descs = 0;
	for (const Binding &b : textures) {
		if (!b.tex || num_descs >= 8)
			return false;
		struct pl_shader_desc &d = descs[num_descs++];
		d.desc.name = b.name;
		d.desc.type = PL_DESC_SAMPLED_TEX;
		d.binding.object = b.tex;
		d.binding.sample_mode = b.linear ? PL_TEX_SAMPLE_LINEAR : PL_TEX_SAMPLE_NEAREST;
		d.binding.address_mode = PL_TEX_ADDRESS_CLAMP;
	}

	// the values are read from the Var objects, which live until this function returns
	struct pl_shader_var svars[8] = {};
	int num_vars = 0;
	for (const Var &v : vars) {
		if (num_vars >= 8)
			return false;
		struct pl_shader_var &sv = svars[num_vars++];
		switch (v.type) {
		case Var::Int:
			sv.var = pl_var_int(v.name);
			sv.data = &v.i;
			break;
		case Var::Float:
			sv.var = pl_var_float(v.name);
			sv.data = &v.f[0];
			break;
		case Var::Vec2:
			sv.var = pl_var_vec2(v.name);
			sv.data = v.f;
			break;
		}
		// uniforms rather than constants baked into the shader, so one compiled pass serves all values
		sv.dynamic = true;
	}

	struct pl_custom_shader custom = {};
	custom.description = pass;
	custom.header = it->second.header.c_str();
	custom.body = it->second.body.c_str();
	custom.input = PL_SHADER_SIG_NONE;
	custom.output = PL_SHADER_SIG_COLOR;
	custom.descriptors = descs;
	custom.num_descriptors = num_descs;
	custom.variables = svars;
	custom.num_variables = num_vars;

	pl_shader sh = pl_dispatch_begin(dispatch_);
	if (!pl_shader_custom(sh, &custom)) {
		pl_dispatch_abort(dispatch_, &sh);
		error_ = std::string("pl_shader_custom failed for ") + pass;
		return false;
	}
	struct pl_dispatch_params dp = {};
	dp.shader = &sh;
	dp.target = target;
	Timer *timer = nullptr;
	if (timing_) {
		// a timer per pass and size: libplacebo asks for a timer to be reused for the same work only
		timer = &timers_[std::string(pass) + "@" + std::to_string(target->params.w)];
		if (!timer->timer)
			timer->timer = pl_timer_create(gpu_);
		dp.timer = timer->timer;
	}
	if (!pl_dispatch_finish(dispatch_, &dp)) {
		error_ = std::string("dispatch failed for ") + pass;
		return false;
	}
	if (timer)
		pollTimer(*timer);
	return true;
}

bool FrameInterpolator::ensureTex(pl_tex *tex, int w, int h, pl_fmt fmt)
{
	const long long max_dim = static_cast<long long>(gpu_->limits.max_tex_2d_dim);
	if (w <= 0 || h <= 0 || w > max_dim || h > max_dim) {
		error_ = "texture size out of range";
		return false;
	}
	struct pl_tex_params p = {};
	p.w = w;
	p.h = h;
	p.format = fmt;
	p.sampleable = true;
	p.renderable = true;
	// lets tools copy results out for checking; costs nothing on the render path
	p.blit_src = (fmt->caps & PL_FMT_CAP_BLITTABLE) != 0;
	if (!pl_tex_recreate(gpu_, tex, &p)) {
		error_ = "pl_tex_recreate failed";
		return false;
	}
	return true;
}

bool FrameInterpolator::prepareSize(int width, int height)
{
	if (width == width_ && height == height_)
		return true;
	reset();
	width_ = 0;
	height_ = 0;
	const int levels = params_.levels;
	const int bs = params_.block_size;
	const int k_full = 2 * params_.coarse_radius + 1;
	level_w_[0] = width;
	level_h_[0] = height;
	for (int l = 1; l < levels; l++) {
		level_w_[l] = (level_w_[l - 1] + 1) / 2;
		level_h_[l] = (level_h_[l - 1] + 1) / 2;
		cols_[l] = ceilDiv(level_w_[l], bs);
		rows_[l] = ceilDiv(level_h_[l], bs);
		for (Pyramid &pyramid : pyramids_)
			if (!ensureTex(&pyramid.level[l], level_w_[l], level_h_[l], fmt_level_))
				return false;
		for (auto &dir : fields_)
			if (!ensureTex(&dir[l], cols_[l], rows_[l], fmt_field_))
				return false;
		const bool coarsest = l == levels - 1;
		// one texel per block and row of the coarse search, or per block, candidate and row of the
		// window when refining
		const int cost_w = cols_[l] * (coarsest ? k_full : kRefineCandidates * (2 * params_.refine_radius + 1));
		const int cost_h = rows_[l];
		if (!ensureTex(&costs_[l], cost_w, cost_h, fmt_cost_))
			return false;
	}
	if (!ensureTex(&final_costs_, cols_[1] * kFinalizeCandidates, rows_[1], fmt_cost_)
		|| !ensureTex(&flow_[0], cols_[1], rows_[1], fmt_field_)
		|| !ensureTex(&flow_[1], cols_[1], rows_[1], fmt_field_)
		|| !ensureTex(&stat_rows_, 1, rows_[1], fmt_sum_)
		|| !ensureTex(&stats_, 1, 1, fmt_sum_))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

void FrameInterpolator::reset()
{
	for (Pyramid &pyramid : pyramids_)
		pyramid.valid = false;
	motion_valid_ = false;
}

bool FrameInterpolator::buildPyramid(Pyramid *pyramid, const struct pl_plane &luma, int component, float luma_scale)
{
	pyramid->valid = false;
	if (!run("luma", pyramid->level[1], { { "fg_plane", luma.texture, false } },
			{ Var::integer("fg_component", component), Var::real("fg_luma_scale", luma_scale) }))
		return false;
	for (int l = 2; l < params_.levels; l++)
		if (!run("down", pyramid->level[l], { { "fg_src", pyramid->level[l - 1], false } }, {}))
			return false;
	pyramid->valid = true;
	return true;
}

bool FrameInterpolator::estimate(const Pyramid &a, const Pyramid &b)
{
	const int bs = params_.block_size;
	const int coarsest = params_.levels - 1;
	const int k_full = 2 * params_.coarse_radius + 1;
	const float lambda = std::floor(params_.lambda * static_cast<float>(bs * bs) / 64.0f + 0.5f);

	for (int dir = 0; dir < 2; dir++) {
		const Pyramid &src = dir == 0 ? a : b;
		const Pyramid &dst = dir == 0 ? b : a;
		pl_tex *field = fields_[dir];
		if (!run("search_full_cost", costs_[coarsest],
				{ { "fg_src", src.level[coarsest], false }, { "fg_dst", dst.level[coarsest], false } },
				{ Var::integer("fg_block_size", bs), Var::integer("fg_radius", params_.coarse_radius),
				  Var::real("fg_lambda", lambda) })
			|| !run("pick", field[coarsest], { { "fg_costs", costs_[coarsest], false } },
				{ Var::integer("fg_tile_w", k_full), Var::integer("fg_tile_h", 1),
				  Var::real("fg_vector_scale", 1.0f), Var::real("fg_sad_scale", 1.0f) }))
			return false;
		for (int l = coarsest - 1; l >= 1; l--) {
			if (!run("search_refine_cost", costs_[l],
					{ { "fg_src", src.level[l], false }, { "fg_dst", dst.level[l], false }, { "fg_parent", field[l + 1], false } },
					{ Var::integer("fg_block_size", bs), Var::integer("fg_radius", params_.refine_radius),
					  Var::real("fg_lambda", lambda) })
				|| !run("pick", field[l], { { "fg_costs", costs_[l], false } },
					{ Var::integer("fg_tile_w", kRefineCandidates * (2 * params_.refine_radius + 1)), Var::integer("fg_tile_h", 1),
					  Var::real("fg_vector_scale", 1.0f), Var::real("fg_sad_scale", 1.0f) }))
				return false;
		}
		// vectors leave level 1 in full resolution pixels, the error as a mean per pixel
		if (!run("finalize_cost", final_costs_,
				{ { "fg_src", src.level[1], false }, { "fg_dst", dst.level[1], false }, { "fg_field", field[1], false } },
				{ Var::integer("fg_block_size", bs), Var::integer("fg_subpel", params_.subpel ? 1 : 0) })
			|| !run("pick", flow_[dir], { { "fg_costs", final_costs_, false } },
				{ Var::integer("fg_tile_w", kFinalizeCandidates), Var::integer("fg_tile_h", 1),
				  Var::real("fg_vector_scale", 2.0f), Var::real("fg_sad_scale", 1.0f / static_cast<float>(bs * bs)) }))
			return false;
	}
	return run("stats_rows", stat_rows_, { { "fg_flow_ab", flow_[0], false }, { "fg_flow_ba", flow_[1], false } }, {})
		&& run("stats", stats_, { { "fg_rows", stat_rows_, false } }, { Var::integer("fg_blocks_x", cols_[1]) });
}

bool FrameInterpolator::warpPlane(int index, const struct pl_plane &a, const struct pl_plane &b, float t)
{
	const struct pl_tex_params &src = a.texture->params;
	const pl_fmt_caps sample_caps = static_cast<pl_fmt_caps>(PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_LINEAR);
	if (!src.sampleable || (src.format->caps & sample_caps) != sample_caps) {
		error_ = "video planes cannot be sampled with linear filtering";
		return false;
	}
	pl_fmt fmt = src.format;
	const pl_fmt_caps out_caps = static_cast<pl_fmt_caps>(renderCaps() | PL_FMT_CAP_LINEAR);
	if ((fmt->caps & out_caps) != out_caps)
		fmt = pl_find_fmt(gpu_, fmt->type, fmt->num_components, fmt->component_depth[0], 0, out_caps);
	if (!fmt) {
		error_ = "no renderable format for a video plane";
		return false;
	}
	if (!ensureTex(&out_planes_[index], src.w, src.h, fmt))
		return false;
	const float sigma = std::max(params_.consistency_sigma, 0.01f);
	return run("warp", out_planes_[index],
		{ { "fg_a", a.texture, true }, { "fg_b", b.texture, true }, { "fg_flow_ab", flow_[0], false },
		  { "fg_flow_ba", flow_[1], false }, { "fg_stats", stats_, false } },
		{ Var::real("fg_t", t), Var::real("fg_inv_sigma2", 1.0f / (sigma * sigma)),
		  Var::vec2("fg_plane_scale", static_cast<float>(src.w) / static_cast<float>(width_),
			  static_cast<float>(src.h) / static_cast<float>(height_)),
		  Var::real("fg_flow_block", static_cast<float>(params_.block_size * 2)),
		  Var::real("fg_scene_cut", params_.scene_cut_mad) });
}

FrameInterpolator::Pyramid *FrameInterpolator::pyramidFor(uint64_t signature, const Pyramid *keep)
{
	for (Pyramid &pyramid : pyramids_)
		if (pyramid.valid && pyramid.signature == signature)
			return &pyramid;
	for (Pyramid &pyramid : pyramids_)
		if (&pyramid != keep)
			return &pyramid;
	return nullptr;
}

bool FrameInterpolator::findLuma(const pl_frame &a, const pl_frame &b, int *plane, int *component) const
{
	if (a.num_planes < 1 || a.num_planes > kMaxPlanes || a.num_planes != b.num_planes)
		return false;
	// luma (or the first channel of RGB) drives the motion search
	*plane = -1;
	*component = 0;
	for (int i = 0; i < a.num_planes; i++) {
		const struct pl_plane &pa = a.planes[i];
		const struct pl_plane &pb = b.planes[i];
		if (!pa.texture || !pb.texture || pa.texture->params.w != pb.texture->params.w
			|| pa.texture->params.h != pb.texture->params.h || pa.components != pb.components)
			return false;
		for (int c = 0; c < pa.components && *plane < 0; c++) {
			if (pa.component_mapping[c] == PL_CHANNEL_Y) {
				*plane = i;
				*component = c;
			}
		}
	}
	return *plane >= 0;
}

bool FrameInterpolator::acquirePair(const pl_frame &a_in, const pl_frame &b_in, int *luma_plane, int *luma_component,
	pl_frame *a, pl_frame *b)
{
	if (!usable_ || !findLuma(a_in, b_in, luma_plane, luma_component))
		return false;
	const struct pl_tex_params &luma_params = a_in.planes[*luma_plane].texture->params;
	if (!prepareSize(luma_params.w, luma_params.h))
		return false;
	// frames mapped from hardware decoders may need to be acquired before use
	*a = a_in;
	*b = b_in;
	if (a->acquire && !a->acquire(gpu_, a))
		return false;
	if (b->acquire && !b->acquire(gpu_, b)) {
		if (a->release)
			a->release(gpu_, a);
		return false;
	}
	return true;
}

void FrameInterpolator::releasePair(pl_frame *a, pl_frame *b)
{
	if (b->release)
		b->release(gpu_, b);
	if (a->release)
		a->release(gpu_, a);
}

bool FrameInterpolator::prepare(const pl_frame &a_in, uint64_t signature_a, const pl_frame &b_in, uint64_t signature_b)
{
	if (!usable_ || signature_a == signature_b)
		return false;
	if (motion_valid_ && motion_a_ == signature_a && motion_b_ == signature_b)
		return true;
	int luma_plane, luma_component;
	pl_frame a, b;
	if (!acquirePair(a_in, b_in, &luma_plane, &luma_component, &a, &b))
		return false;
	const bool ok = estimatePair(a, signature_a, b, signature_b, luma_plane, luma_component);
	releasePair(&a, &b);
	if (!ok)
		reset();
	return ok;
}

bool FrameInterpolator::estimatePair(const pl_frame &a, uint64_t signature_a, const pl_frame &b, uint64_t signature_b,
	int luma_plane, int luma_component)
{
	if (motion_valid_ && motion_a_ == signature_a && motion_b_ == signature_b)
		return true;
	motion_valid_ = false;
	bool ok = true;
	Pyramid *pa = pyramidFor(signature_a, nullptr);
	if (!pa->valid || pa->signature != signature_a) {
		pa->signature = signature_a;
		ok = buildPyramid(pa, a.planes[luma_plane], luma_component, lumaScale(a.repr.bits));
	}
	Pyramid *pb = ok ? pyramidFor(signature_b, pa) : nullptr;
	if (ok && (!pb->valid || pb->signature != signature_b)) {
		pb->signature = signature_b;
		ok = buildPyramid(pb, b.planes[luma_plane], luma_component, lumaScale(b.repr.bits));
	}
	ok = ok && estimate(*pa, *pb);
	if (ok) {
		motion_valid_ = true;
		motion_a_ = signature_a;
		motion_b_ = signature_b;
		pairs_estimated_++;
	}
	return ok;
}

bool FrameInterpolator::interpolate(const pl_frame &a_in, uint64_t signature_a, const pl_frame &b_in,
	uint64_t signature_b, float t, pl_frame *out)
{
	if (!usable_ || !out || signature_a == signature_b)
		return false;
	int luma_plane, luma_component;
	pl_frame a, b;
	if (!acquirePair(a_in, b_in, &luma_plane, &luma_component, &a, &b))
		return false;
	bool ok = estimatePair(a, signature_a, b, signature_b, luma_plane, luma_component);
	const float tc = std::clamp(t, 0.0f, 1.0f);
	for (int i = 0; ok && i < a.num_planes; i++)
		ok = warpPlane(i, a.planes[i], b.planes[i], tc);
	releasePair(&a, &b);
	if (!ok) {
		reset();
		return false;
	}

	*out = a_in;
	for (int i = 0; i < a_in.num_planes; i++)
		out->planes[i].texture = out_planes_[i];
	// the planes are ours now: nothing to acquire or release
	out->acquire = nullptr;
	out->release = nullptr;
	frames_generated_++;
	return true;
}
