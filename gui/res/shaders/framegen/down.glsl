// Next level of the luma pyramid. fg_src: the finer level

//!BODY
ivec2 p = 2 * ivec2(gl_FragCoord.xy);
float sum = fg_texel(fg_src, p) + fg_texel(fg_src, p + ivec2(1, 0))
    + fg_texel(fg_src, p + ivec2(0, 1)) + fg_texel(fg_src, p + ivec2(1, 1));
color = vec4(floor((sum + 2.0) / 4.0), 0.0, 0.0, 1.0);
