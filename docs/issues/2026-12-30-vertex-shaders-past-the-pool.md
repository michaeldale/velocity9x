# HD 4600: vertex shaders past the first 49,152 DWORDs were not kept

Date: 2026-12-30. **Status: fixed; no game was run on the HD 4600 to show it.**

Found in logs of the RTX 3080, which does not use this store: the core keeps every
DirectX 9 vertex shader for cards that take the HD 4600's path, in a pool of
49,152 DWORDs. One level of Portal names 587 shaders of 143,841. From about the
211th on they were dropped (`vs9-func-lost`), and nothing under one would be drawn.

The store takes memory in blocks as it needs it now (`d3d_vs9_funcs.c`), up to
4,096 shaders. The host test keeps 1,200 and reads each back.
