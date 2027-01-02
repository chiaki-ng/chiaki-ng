# Frame interpolation shaders

Block motion estimation and motion compensated blending for `FrameInterpolator`
(`gui/src/framegen.cpp`). Every pass is a fragment shader that writes one texel per invocation
(`gl_FragCoord`), with no dependency between texels, and the code stays within what both
desktop GLSL and GLSL ES accept, so the passes can also be checked outside libplacebo.

File format: helper functions first (the `header` of `pl_custom_shader`), then a line
`//!BODY`, then the statements that set `vec4 color`. `common.glsl` holds helpers only and is
put in front of every other header. Textures and variables are named `fg_*` and declared by
the host. Code must stay valid GLSL 4.10 and GLSL ES 3.00: explicit int/float conversions.

Luma is kept as 8-bit integer values in float textures, so the sums match the reference exactly.

Searching is split in two passes so that the GPU has enough parallel work: a `*_cost` pass
computes the lowest cost of one row of candidate vectors of one block per texel (the texels of a
block sit side by side), then `pick` keeps the lowest cost per block. Costs are exact integers in
32-bit float textures. A texel per row rather than per vector keeps `pick` short: picking among
169 texels per block was slower on Apple GPUs than the search itself, because each texel of a
pick reads from a different block (measured on an M4: about a quarter less GPU time per pair of frames).

| Pass | Writes | Per texel |
|---|---|---|
| luma | pyramid level 1 | 2x2 average of 8-bit luma from the video plane |
| down | next pyramid level | 2x2 average |
| search_full_cost | costs, coarsest level | best of one row (fixed dy) of a full search, radius `fg_radius` |
| search_refine_cost | costs, finer level | best of one row of a window around one of 6 candidates from the coarser level |
| finalize_cost | costs, finest level | the 3x3 median vector or one of 8 half-pixel offsets around it |
| pick | vectors of a level | lowest cost of the block's texels |
| stats_rows, stats | 1 x rows, then 1x1 | mean match error of both directions (scene cuts) |
| warp | one plane of the output frame | motion compensated blend of A and B |

Per pair of frames: 6 pyramid passes, 8 per direction, 2 for the statistics (24). Per output
frame: one warp per plane.
