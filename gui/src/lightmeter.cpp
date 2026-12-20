// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "lightmeter.h"

#include <libplacebo/dispatch.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>

// The brightness samples add up in 32 bits: this many of 10000 nits, in half nits, still fit
static constexpr double max_samples = 200000;
static constexpr double total_scale = 2;
static constexpr int group_size = 16;

namespace
{
	// As laid out in the shader's storage buffer
	struct Sample
	{
		uint32_t peak;
		uint32_t total;
		uint32_t samples;
		uint32_t above;
		uint32_t marker;
		uint32_t near_white;
	};
}

static constexpr const char *sample_fields[] = {"level_peak", "level_total", "level_samples", "level_above", "level_marker", "level_near_white"};
static_assert(sizeof(Sample) == std::size(sample_fields) * sizeof(uint32_t));

// Both shaders read the picture's encoded RGB as nits
static constexpr const char *nits_glsl = R"(
vec3 picture_nits(vec3 value, bool pq)
{
	if(!pq)
	{
		value = max(value, vec3(0.0));
		return 100.0 * mix(value / 4.5, pow((value + vec3(0.099)) / 1.099, vec3(1.0 / 0.45)), step(vec3(0.081), value));
	}
	vec3 p = pow(clamp(value, 0.0, 1.0), vec3(32.0 / 2523.0));
	return 10000.0 * pow(max(p - vec3(0.8359375), vec3(0.0)) / max(vec3(18.8515625) - 18.6875 * p, vec3(1e-7)), vec3(16384.0 / 2610.0));
}
float luminance(vec3 nits, bool wide)
{
	return max(dot(nits, wide ? vec3(0.2627, 0.6780, 0.0593) : vec3(0.2126, 0.7152, 0.0722)), 0.0);
}
)";

static constexpr const char *draw_glsl = R"(
vec3 heat(float nits)
{
	if(nits < 100.0)
		return mix(vec3(0.02, 0.10, 0.55), vec3(0.0, 0.85, 1.0), nits / 100.0);
	if(nits < 203.0)
		return mix(vec3(0.0, 0.85, 1.0), vec3(0.15, 1.0, 0.20), (nits - 100.0) / 103.0);
	if(nits < 400.0)
		return mix(vec3(0.15, 1.0, 0.20), vec3(1.0, 0.92, 0.0), (nits - 203.0) / 197.0);
	if(nits < 1000.0)
		return mix(vec3(1.0, 0.92, 0.0), vec3(1.0, 0.05, 0.0), (nits - 400.0) / 600.0);
	return mix(vec3(1.0, 0.05, 0.0), vec3(1.0, 0.0, 1.0), min((nits - 1000.0) / 3000.0, 1.0));
}
vec3 highlights(vec3 nits, float level, bool pq)
{
	vec3 base = clamp(nits / (pq ? 203.0 : 100.0), 0.0, 1.0) * 0.35;
	return mix(mix(base, vec3(0.0, 0.9, 1.0), smoothstep(203.0, 260.0, level)), vec3(1.0, 0.0, 1.0), smoothstep(900.0, 1000.0, level));
}
// From colours where 1 is SDR white back to how the picture is encoded
vec3 picture_encoded(vec3 rgb, bool pq, bool wide)
{
	if(wide)
		rgb = vec3(dot(rgb, vec3(0.6274, 0.3293, 0.0433)), dot(rgb, vec3(0.0691, 0.9195, 0.0114)), dot(rgb, vec3(0.0164, 0.0880, 0.8956)));
	rgb = clamp(rgb, 0.0, 1.0);
	if(!pq)
		return pow(rgb, vec3(1.0 / 2.2));
	vec3 p = pow(rgb * 0.0203, vec3(2610.0 / 16384.0));
	return pow((vec3(0.8359375) + 18.8515625 * p) / (vec3(1.0) + 18.6875 * p), vec3(2523.0 / 32.0));
}
)";

LightMeter::LightMeter()
{
	hook.stages = PL_HOOK_RGB;
	hook.input = PL_HOOK_SIG_TEX;
	hook.priv = this;
	hook.hook = Run;
}

const pl_hook *LightMeter::Hook(pl_gpu gpu, const Request &next)
{
	Collect(gpu);
	request = next;
	if(!request.measure && request.analysis == PictureAnalysis::Off)
		return nullptr;
	// A rendered frame is kept for as long as its hooks stay the same, so a moved marker has to show here
	hook.signature = 0x6c696768746d7472ull;
	if(request.analysis != PictureAnalysis::Off)
	{
		hook.signature ^= static_cast<uint64_t>(request.analysis) << 60;
		hook.signature ^= static_cast<uint64_t>(std::bit_cast<uint32_t>(request.marker_x)) << 28;
		hook.signature ^= std::bit_cast<uint32_t>(request.marker_y);
	}
	return &hook;
}

void LightMeter::Reset()
{
	levels = {};
	for(Slot &slot : measured_slots)
		slot.stale = slot.pending;
}

void LightMeter::Destroy(pl_gpu gpu)
{
	for(Slot &slot : measured_slots)
	{
		pl_buf_destroy(gpu, &slot.buffer);
		slot.pending = false;
	}
}

void LightMeter::Collect(pl_gpu gpu)
{
	for(Slot &slot : measured_slots)
	{
		if(!slot.pending || pl_buf_poll(gpu, slot.buffer, 0))
			continue;
		slot.pending = false;
		if(std::exchange(slot.stale, false))
			continue;
		Sample sample = {};
		if(!pl_buf_read(gpu, slot.buffer, 0, &sample, sizeof(sample)) || !sample.samples)
			continue;
		const double samples = sample.samples;
		const auto now = std::chrono::steady_clock::now();
		// The console can change between SDR and HDR, which starts the judgement again
		if(!levels.measurements || levels.hdr != slot.hdr)
		{
			first_measured = now;
			levels.most_above_percent = levels.most_near_white_percent = 0;
		}
		levels.measurements++;
		levels.hdr = slot.hdr;
		levels.seconds = std::chrono::duration<double>(now - first_measured).count();
		levels.peak = std::bit_cast<float>(sample.peak);
		levels.average = sample.total / total_scale / samples;
		levels.above_percent = sample.above * 100.0 / samples;
		levels.marker = std::bit_cast<float>(sample.marker);
		levels.most_above_percent = std::max(levels.most_above_percent, levels.above_percent);
		levels.most_near_white_percent = std::max(levels.most_near_white_percent, sample.near_white * 100.0 / samples);
		levels.max_cll = std::max(levels.max_cll, levels.peak);
		levels.max_fall = std::max(levels.max_fall, levels.average);
	}
}

pl_hook_res LightMeter::Run(void *priv, const pl_hook_params *params)
{
	auto *meter = static_cast<LightMeter *>(priv);
	if(meter->request.measure && params->gpu->glsl.compute)
		meter->Measure(*params);
	if(meter->request.analysis == PictureAnalysis::Off)
		return {.output = PL_HOOK_SIG_NONE};
	return meter->Draw(*params);
}

static bool IsPq(const pl_hook_params &params) { return params.color.transfer == PL_COLOR_TRC_PQ; }
static bool IsWide(const pl_hook_params &params) { return params.color.primaries == PL_COLOR_PRIM_BT_2020; }

static pl_shader_desc PictureDescriptor(const pl_hook_params &params)
{
	pl_shader_desc descriptor = {};
	descriptor.desc.name = "picture";
	descriptor.desc.type = PL_DESC_SAMPLED_TEX;
	descriptor.binding.object = params.tex;
	descriptor.binding.address_mode = PL_TEX_ADDRESS_CLAMP;
	descriptor.binding.sample_mode = PL_TEX_SAMPLE_NEAREST;
	return descriptor;
}

void LightMeter::Measure(const pl_hook_params &params)
{
	const auto slot = std::ranges::find_if(measured_slots, [&](const Slot &candidate) {
		return !candidate.pending && (!candidate.buffer || !pl_buf_poll(params.gpu, candidate.buffer, 0));
	});
	// The GPU is behind, so this frame goes unmeasured
	if(slot == measured_slots.end())
		return;
	if(!slot->buffer)
	{
		pl_buf_params buffer = {};
		buffer.size = sizeof(Sample);
		buffer.host_writable = true;
		buffer.host_readable = true;
		buffer.storable = true;
		slot->buffer = pl_buf_create(params.gpu, &buffer);
		if(!slot->buffer)
			return;
	}
	const Sample empty = {};
	pl_buf_write(params.gpu, slot->buffer, 0, &empty, sizeof(empty));

	const float width = std::abs(pl_rect_w(params.rect));
	const float height = std::abs(pl_rect_h(params.rect));
	const float origin[2] = {std::min(params.rect.x0, params.rect.x1), std::min(params.rect.y0, params.rect.y1)};
	const float size[2] = {width, height};
	const float stride = static_cast<float>(std::max(1.0, std::ceil(std::sqrt(width * static_cast<double>(height) / max_samples))));
	const float marker[2] = {request.marker_x, request.marker_y};
	const float pq = IsPq(params);
	const float wide = IsWide(params);
	const float white = IsPq(params) ? 203 : 100;
	const pl_shader_var variables[] = {
		{.var = pl_var_vec2("origin"), .data = origin},
		{.var = pl_var_vec2("extent"), .data = size},
		{.var = pl_var_float("spacing"), .data = &stride},
		{.var = pl_var_vec2("marker_at"), .data = marker, .dynamic = true},
		{.var = pl_var_float("is_pq"), .data = &pq},
		{.var = pl_var_float("is_wide"), .data = &wide},
		{.var = pl_var_float("white_nits"), .data = &white},
	};
	pl_buffer_var fields[std::size(sample_fields)];
	for(size_t i = 0; i < std::size(sample_fields); i++)
	{
		fields[i].var = pl_var_uint(sample_fields[i]);
		fields[i].layout = pl_std430_layout(i * sizeof(uint32_t), &fields[i].var);
	}
	pl_shader_desc descriptors[2] = {PictureDescriptor(params)};
	descriptors[1].desc.name = "Levels";
	descriptors[1].desc.type = PL_DESC_BUF_STORAGE;
	descriptors[1].desc.access = PL_DESC_ACCESS_READWRITE;
	descriptors[1].binding.object = slot->buffer;
	descriptors[1].buffer_vars = fields;
	descriptors[1].num_buffer_vars = std::size(fields);

	pl_custom_shader custom = {};
	custom.description = "brightness measurement";
	custom.header = nits_glsl;
	custom.body = R"(
	vec2 texels = vec2(textureSize(picture, 0));
	vec2 offset = (vec2(gl_GlobalInvocationID.xy) + vec2(0.5)) * spacing;
	if(offset.x < extent.x && offset.y < extent.y)
	{
		vec3 nits = picture_nits(textureLod(picture, (floor(origin + offset) + vec2(0.5)) / texels, 0.0).rgb, is_pq > 0.5);
		float top = clamp(max(nits.r, max(nits.g, nits.b)), 0.0, 10000.0);
		atomicMax(level_peak, floatBitsToUint(top));
		atomicAdd(level_total, uint(top * 2.0 + 0.5));
		atomicAdd(level_samples, 1u);
		if(top > white_nits * 1.05)
			atomicAdd(level_above, 1u);
		else if(top > white_nits * 0.9)
			atomicAdd(level_near_white, 1u);
	}
	if(gl_GlobalInvocationID.xy == uvec2(0u))
	{
		vec2 at = origin + min(floor(marker_at * extent), extent - vec2(1.0)) + vec2(0.5);
		level_marker = floatBitsToUint(luminance(picture_nits(textureLod(picture, at / texels, 0.0).rgb, is_pq > 0.5), is_wide > 0.5));
	}
)";
	custom.input = PL_SHADER_SIG_NONE;
	custom.output = PL_SHADER_SIG_NONE;
	custom.descriptors = descriptors;
	custom.num_descriptors = std::size(descriptors);
	custom.variables = variables;
	custom.num_variables = std::size(variables);
	custom.compute = true;
	custom.compute_group_size[0] = group_size;
	custom.compute_group_size[1] = group_size;

	pl_shader shader = pl_dispatch_begin(params.dispatch);
	if(!pl_shader_custom(shader, &custom))
	{
		pl_dispatch_abort(params.dispatch, &shader);
		return;
	}
	pl_dispatch_compute_params dispatch = {};
	dispatch.shader = &shader;
	dispatch.dispatch_size[0] = static_cast<int>(std::ceil(width / stride / group_size));
	dispatch.dispatch_size[1] = static_cast<int>(std::ceil(height / stride / group_size));
	dispatch.dispatch_size[2] = 1;
	slot->hdr = IsPq(params);
	slot->pending = pl_dispatch_compute(params.dispatch, &dispatch);
}

pl_hook_res LightMeter::Draw(const pl_hook_params &params)
{
	pl_hook_res result = {.output = PL_HOOK_SIG_NONE};
	const pl_fmt format = pl_find_vertex_fmt(params.gpu, PL_FMT_FLOAT, 2);
	if(!format)
		return result;
	const pl_rect2df &rect = params.rect;
	const float corners[4][2] = {{rect.x0, rect.y0}, {rect.x1, rect.y0}, {rect.x0, rect.y1}, {rect.x1, rect.y1}};
	pl_shader_va position = {};
	position.attr.name = "texel";
	position.attr.fmt = format;
	for(int i = 0; i < 4; i++)
		position.data[i] = corners[i];
	const float pq = IsPq(params);
	const float wide = IsWide(params);
	const float heatmap = request.analysis == PictureAnalysis::Heatmap;
	const float marker[2] = {rect.x0 + request.marker_x * pl_rect_w(rect), rect.y0 + request.marker_y * pl_rect_h(rect)};
	const float radius = std::abs(pl_rect_h(rect)) / 90;
	const pl_shader_var variables[] = {
		{.var = pl_var_float("is_pq"), .data = &pq},
		{.var = pl_var_float("is_wide"), .data = &wide},
		{.var = pl_var_float("is_heatmap"), .data = &heatmap},
		{.var = pl_var_vec2("marker_texel"), .data = marker, .dynamic = true},
		{.var = pl_var_float("marker_radius"), .data = &radius},
	};
	const pl_shader_desc descriptor = PictureDescriptor(params);

	const std::string header = std::string(nits_glsl) + draw_glsl;
	pl_custom_shader custom = {};
	custom.description = "brightness analysis";
	custom.header = header.c_str();
	custom.body = R"(
	color = textureLod(picture, texel / vec2(textureSize(picture, 0)), 0.0);
	vec3 nits = picture_nits(color.rgb, is_pq > 0.5);
	float level = luminance(nits, is_wide > 0.5);
	vec3 shown = is_heatmap > 0.5 ? heat(level) : highlights(nits, level, is_pq > 0.5);
	// A white ring in a black one stands out on every colour
	float ring = abs(distance(texel, marker_texel) - marker_radius) / marker_radius;
	if(ring < 0.4)
		shown = vec3(ring < 0.2 ? 1.0 : 0.0);
	color.rgb = picture_encoded(shown, is_pq > 0.5, is_wide > 0.5);
)";
	custom.input = PL_SHADER_SIG_NONE;
	custom.output = PL_SHADER_SIG_COLOR;
	custom.descriptors = &descriptor;
	custom.num_descriptors = 1;
	custom.variables = variables;
	custom.num_variables = std::size(variables);
	custom.vertex_attribs = &position;
	custom.num_vertex_attribs = 1;
	custom.output_w = static_cast<int>(std::lround(std::abs(pl_rect_w(rect))));
	custom.output_h = static_cast<int>(std::lround(std::abs(pl_rect_h(rect))));

	pl_shader shader = pl_dispatch_begin(params.dispatch);
	if(!pl_shader_custom(shader, &custom))
	{
		pl_dispatch_abort(params.dispatch, &shader);
		return result;
	}
	result.output = PL_HOOK_SIG_COLOR;
	result.sh = shader;
	result.repr = params.repr;
	result.color = params.color;
	result.components = params.components;
	result.rect = params.rect;
	return result;
}
