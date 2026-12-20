// Picks the lowest cost per block from a cost texture of search_full_cost, search_refine_cost or
// finalize_cost: fg_costs holds (cost, sad, vx, vy) in a tile of fg_tile_w x fg_tile_h texels per
// block (all three passes use one row of texels), scanned row-major; on equal cost the first wins.
// fg_vector_scale: factor for the vector, fg_sad_scale: factor for the sad
// writes (vx, vy, sad, 0) after scaling

//!BODY
ivec2 tile = ivec2(fg_tile_w, fg_tile_h);
ivec2 origin = ivec2(gl_FragCoord.xy) * tile;
vec4 best = vec4(1e38, 0.0, 0.0, 0.0);
for (int y = 0; y < fg_tile_h; y++) {
    for (int x = 0; x < fg_tile_w; x++) {
        vec4 c = texelFetch(fg_costs, origin + ivec2(x, y), 0);
        if (c.x < best.x)
            best = c;
    }
}
color = vec4(best.zw * fg_vector_scale, best.y * fg_sad_scale, 0.0);
