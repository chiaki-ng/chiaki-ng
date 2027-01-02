// Full search at the coarsest level. One texel per block and vertical offset: it tries every
// horizontal offset of that row and keeps the cheapest (the first on equal cost).
// The target holds 2r+1 texels per block side by side, slot = dy + r; the vector is (dx, dy).
// fg_src, fg_dst: the level of the frame the blocks belong to and of the frame they are searched in
// fg_block_size, fg_radius, fg_lambda: block size, search radius, cost per pixel of vector length
// writes (cost, sad, vx, vy), vectors in pixels of this level; pick.glsl chooses per block

//!BODY
int k = 2 * fg_radius + 1;
ivec2 p = ivec2(gl_FragCoord.xy);
ivec2 block = ivec2(p.x / k, p.y);
int dy = p.x - block.x * k - fg_radius;
ivec2 origin = block * fg_block_size;
vec4 best = vec4(1e38, 0.0, 0.0, 0.0);
for (int dx = -fg_radius; dx <= fg_radius; dx++) {
    ivec2 v = ivec2(dx, dy);
    float sad = fg_block_sad(fg_src, fg_dst, origin, fg_block_size, v);
    float cost = sad + fg_lambda * float(abs(dx) + abs(dy));
    if (cost < best.x)
        best = vec4(cost, sad, vec2(v));
}
color = best;
