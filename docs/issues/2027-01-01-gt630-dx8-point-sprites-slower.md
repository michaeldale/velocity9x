# GeForce GT 630: DirectX 8's point sprites at half the speed since DirectX 9 is offered

Date: 2027-01-01. Open, speed only. M-5F8HGW, 3DMark 2001 SE's point sprite test.

| Boot | DirectX 9 | MSprites/s |
|---|---|---|
| 5 | off | 0.9, 0.8 |
| 8 | pixel shaders | 0.5 |
| 9 | all but 3.0 | 0.5 |

By reading: an engine with `V9X_D3D_DX9_POINT` is told of sized points by DirectX 8 too, on
a T&L device (`v9x_d3d_points_sized`), and the core then makes each point's triangles on the
processor. Without it the runtime makes them, and they come as triangles. The chip's vertex
programs make points, but only in a DirectX 9 context (`v9x_d3d_vs9_draw` returns at once in
another). The RTX 3080 has the same table entry; not measured there with and without.

What could be tried: the chip's points in a DirectX 8 context, or not claiming them there.
