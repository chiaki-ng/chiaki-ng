// Sum of the match errors of both directions per row of blocks (first half of stats).
// fg_flow_ab, fg_flow_ba: outputs of the finalize pick; target: 1 x rows

//!BODY
int y = int(gl_FragCoord.y);
int width = textureSize(fg_flow_ab, 0).x;
float sum = 0.0;
for (int x = 0; x < width; x++)
    sum += texelFetch(fg_flow_ab, ivec2(x, y), 0).z + texelFetch(fg_flow_ba, ivec2(x, y), 0).z;
color = vec4(sum, 0.0, 0.0, 1.0);
