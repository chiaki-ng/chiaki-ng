// Level 1 of the luma pyramid, straight from the video plane holding luma.
// fg_plane: the plane, fg_component: which of its components is luma,
// fg_luma_scale: factor from the sampled value to 8-bit luma (depends on bit depth and shift)

float fg_luma8(ivec2 p)
{
    ivec2 size = textureSize(fg_plane, 0);
    vec4 v = texelFetch(fg_plane, clamp(p, ivec2(0), size - ivec2(1)), 0);
    return floor(v[fg_component] * fg_luma_scale + 0.5);
}

//!BODY
ivec2 p = 2 * ivec2(gl_FragCoord.xy);
float sum = fg_luma8(p) + fg_luma8(p + ivec2(1, 0)) + fg_luma8(p + ivec2(0, 1)) + fg_luma8(p + ivec2(1, 1));
color = vec4(floor((sum + 2.0) / 4.0), 0.0, 0.0, 1.0);
