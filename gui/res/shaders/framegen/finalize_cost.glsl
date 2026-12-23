// Finest level: 3x3 median of the vectors, then half-pixel refinement, cost of one candidate of
// one block per texel. The target holds 9 x 1 texels per block: the median vector, then the 8
// half-pixel offsets around it (row-major, the center skipped).
// fg_field: picked vectors of the finest level, fg_src, fg_dst, fg_block_size: as in the searches,
// fg_subpel: 1 to refine to half a pixel
// writes (sad, sad, vx, vy), vectors in pixels of this level; pick.glsl chooses per block

float fg_median9(float v[9])
{
    for (int i = 1; i < 9; i++) {
        float x = v[i];
        int j = i;
        while (j > 0 && v[j - 1] > x) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = x;
    }
    return v[4];
}

//!BODY
ivec2 p = ivec2(gl_FragCoord.xy);
ivec2 block = ivec2(p.x / 9, p.y);
int slot = p.x - block.x * 9;
ivec2 field_size = textureSize(fg_field, 0);
float wx[9];
float wy[9];
int k = 0;
for (int dy = -1; dy <= 1; dy++) {
    for (int dx = -1; dx <= 1; dx++) {
        vec2 v = texelFetch(fg_field, clamp(block + ivec2(dx, dy), ivec2(0), field_size - ivec2(1)), 0).xy;
        wx[k] = v.x;
        wy[k] = v.y;
        k++;
    }
}
vec2 center = vec2(fg_median9(wx), fg_median9(wy));
ivec2 origin = block * fg_block_size;
if (slot == 0) {
    float sad = fg_block_sad(fg_src, fg_dst, origin, fg_block_size, fg_ivec(center));
    color = vec4(sad, sad, center);
} else if (fg_subpel != 0) {
    int i = slot < 5 ? slot - 1 : slot;
    vec2 v = center + 0.5 * vec2(float(i % 3 - 1), float(i / 3 - 1));
    float sad = fg_block_sad_subpel(fg_src, fg_dst, origin, fg_block_size, v);
    color = vec4(sad, sad, v);
} else {
    color = vec4(1e30, 0.0, center);
}
