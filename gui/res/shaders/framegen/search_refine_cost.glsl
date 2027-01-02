// Search at a finer level. Candidates come only from the coarser level (fg_parent), never from
// neighbours on this level, so blocks do not depend on each other: the predicted vector, the
// vectors of the 4 neighbours of the parent block, zero. One texel per block, candidate and row of
// a +-r window around the candidate: it tries the offsets of that row and keeps the cheapest (the
// first on equal cost). The target holds 6 x (2r+1) texels per block side by side, candidate-major.
// fg_src, fg_dst, fg_block_size, fg_lambda: as in search_full_cost; fg_radius: window radius
// writes (cost, sad, vx, vy), vectors in pixels of this level; pick.glsl chooses per block

ivec2 fg_parent_vector(ivec2 p)
{
    return 2 * fg_ivec(texelFetch(fg_parent, p, 0).xy);
}

//!BODY
int k = 2 * fg_radius + 1;
ivec2 p = ivec2(gl_FragCoord.xy);
ivec2 block = ivec2(p.x / (6 * k), p.y);
int rest = p.x - block.x * 6 * k;
int slot = rest / k;
int dy = rest - slot * k - fg_radius;

ivec2 parent_size = textureSize(fg_parent, 0);
ivec2 pb = clamp(block / 2, ivec2(0), parent_size - ivec2(1));
ivec2 pred = fg_parent_vector(pb);
ivec2 candidate = ivec2(0);
bool valid = true;
if (slot == 0) {
    candidate = pred;
} else if (slot <= 4) {
    const ivec2 offsets[4] = ivec2[4](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    ivec2 n = pb + offsets[slot - 1];
    valid = n.x >= 0 && n.y >= 0 && n.x < parent_size.x && n.y < parent_size.y;
    if (valid)
        candidate = fg_parent_vector(n);
}
ivec2 origin = block * fg_block_size;
vec4 best = vec4(1e30, 0.0, vec2(candidate + ivec2(-fg_radius, dy)));
if (valid) {
    best.x = 1e38;
    for (int dx = -fg_radius; dx <= fg_radius; dx++) {
        ivec2 v = candidate + ivec2(dx, dy);
        float sad = fg_block_sad(fg_src, fg_dst, origin, fg_block_size, v);
        float cost = sad + fg_lambda * float(abs(v.x - pred.x) + abs(v.y - pred.y));
        if (cost < best.x)
            best = vec4(cost, sad, vec2(v));
    }
}
color = best;
