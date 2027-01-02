// One plane of the frame at time fg_t between A (0) and B (1).
// fg_a, fg_b: the plane of A and of B (linear sampling), fg_flow_ab, fg_flow_ba: vectors from
// finalize, fg_stats: output of stats, fg_plane_scale: plane pixels per full resolution pixel,
// fg_flow_block: full resolution pixels per vector, fg_inv_sigma2: 1 / sigma^2 of the
// consistency weight, fg_scene_cut: match error above which the pair is a scene cut

// vector at a full resolution position, bilinear between block centers
vec2 fg_flow(sampler2D flow, vec2 pos)
{
    vec2 g = (pos + vec2(0.5)) / fg_flow_block - vec2(0.5);
    ivec2 size = textureSize(flow, 0);
    vec2 f = floor(g);
    vec2 w = clamp(g - f, 0.0, 1.0);
    ivec2 p0 = ivec2(f);
    ivec2 p1 = clamp(p0 + ivec2(1), ivec2(0), size - ivec2(1));
    p0 = clamp(p0, ivec2(0), size - ivec2(1));
    vec2 v00 = texelFetch(flow, p0, 0).xy;
    vec2 v10 = texelFetch(flow, ivec2(p1.x, p0.y), 0).xy;
    vec2 v01 = texelFetch(flow, ivec2(p0.x, p1.y), 0).xy;
    vec2 v11 = texelFetch(flow, p1, 0).xy;
    vec2 top = v00 + (v10 - v00) * w.x;
    vec2 bottom = v01 + (v11 - v01) * w.x;
    return top + (bottom - top) * w.y;
}

// squared mismatch of going along forward and then back along backward from pos
float fg_mismatch2(sampler2D forward, sampler2D backward, vec2 pos)
{
    vec2 u = fg_flow(forward, pos);
    vec2 e = u + fg_flow(backward, pos + u);
    return dot(e, e);
}

//!BODY
vec2 plane_size = vec2(textureSize(fg_a, 0));
if (texelFetch(fg_stats, ivec2(0), 0).r > fg_scene_cut) {
    // a scene cut: A stays until B is due
    color = texture(fg_a, gl_FragCoord.xy / plane_size);
} else {
    float t = fg_t;
    float s = 1.0 - t;
    vec2 pos = gl_FragCoord.xy / fg_plane_scale - vec2(0.5);
    vec2 f01 = fg_flow(fg_flow_ab, pos);
    vec2 f10 = fg_flow(fg_flow_ba, pos);
    // linear motion: flow from the intermediate frame to A and to B
    vec2 ft0 = -s * t * f01 + t * t * f10;
    vec2 ft1 = s * s * f01 - t * s * f10;
    // samples from areas that only exist in one of the frames get little weight
    float w0 = s / (1.0 + fg_mismatch2(fg_flow_ab, fg_flow_ba, pos + ft0) * fg_inv_sigma2);
    float w1 = t / (1.0 + fg_mismatch2(fg_flow_ba, fg_flow_ab, pos + ft1) * fg_inv_sigma2);
    vec4 va = texture(fg_a, (gl_FragCoord.xy + ft0 * fg_plane_scale) / plane_size);
    vec4 vb = texture(fg_b, (gl_FragCoord.xy + ft1 * fg_plane_scale) / plane_size);
    float sum = w0 + w1;
    color = sum > 1e-6 ? (w0 * va + w1 * vb) / sum : (t < 0.5 ? va : vb);
}
