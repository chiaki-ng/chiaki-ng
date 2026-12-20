// Mean match error per pixel of both directions, into a 1x1 texture (scene cut detection).
// fg_rows: output of stats_rows, fg_blocks_x: blocks per row

//!BODY
int rows = textureSize(fg_rows, 0).y;
float sum = 0.0;
for (int y = 0; y < rows; y++)
    sum += texelFetch(fg_rows, ivec2(0, y), 0).r;
color = vec4(sum / (2.0 * float(rows * fg_blocks_x)), 0.0, 0.0, 1.0);
