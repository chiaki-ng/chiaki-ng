// Helpers shared by all frame interpolation passes.

// texel of a single channel texture, coordinates clamped to the edges
float fg_texel(sampler2D tex, ivec2 p)
{
    ivec2 size = textureSize(tex, 0);
    return texelFetch(tex, clamp(p, ivec2(0), size - ivec2(1)), 0).r;
}

// bilinear sample in pixel coordinates (pixel centers at integer positions), edges repeat
float fg_bilinear(sampler2D tex, vec2 p)
{
    vec2 f = floor(p);
    vec2 w = p - f;
    ivec2 i = ivec2(f);
    float p00 = fg_texel(tex, i);
    float p10 = fg_texel(tex, i + ivec2(1, 0));
    float p01 = fg_texel(tex, i + ivec2(0, 1));
    float p11 = fg_texel(tex, i + ivec2(1, 1));
    float top = p00 + (p10 - p00) * w.x;
    float bottom = p01 + (p11 - p01) * w.x;
    return top + (bottom - top) * w.y;
}

// sum of absolute differences between the block of src at origin and dst at origin + v
float fg_block_sad(sampler2D src, sampler2D dst, ivec2 origin, int block_size, ivec2 v)
{
    float sad = 0.0;
    for (int y = 0; y < block_size; y++) {
        for (int x = 0; x < block_size; x++) {
            ivec2 p = origin + ivec2(x, y);
            sad += abs(fg_texel(src, p) - fg_texel(dst, p + v));
        }
    }
    return sad;
}

float fg_block_sad_subpel(sampler2D src, sampler2D dst, ivec2 origin, int block_size, vec2 v)
{
    float sad = 0.0;
    for (int y = 0; y < block_size; y++) {
        for (int x = 0; x < block_size; x++) {
            ivec2 p = origin + ivec2(x, y);
            sad += abs(fg_texel(src, p) - fg_bilinear(dst, vec2(p) + v));
        }
    }
    return sad;
}

ivec2 fg_ivec(vec2 v)
{
    return ivec2(floor(v + vec2(0.5)));
}
