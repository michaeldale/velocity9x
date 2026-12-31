# Bands against interleaved rows, on the development PC

2026-12-29. A cost model for
[`software-d3d-batch-queue.md`](../../plans/software-d3d-batch-queue.md), not a
measurement of any Windows 98 PC.

`bench.c` draws one list of triangles once whole, once as four sets of every
fourth row (`v9x_d3d_raster_triangle_rows`) and once as four sets of bands
(`v9x_soft_queue_draw_bands`). The four sets run one after another on one
processor; the longest is the time shown. So no hand-over, wait or shared memory
bus is in it. Best of nine.

`bands-16.txt` is the band height in the tree. Other heights were set by editing
`V9X_SOFT_QUEUE_BAND_SHIFT`; their output is in `bands-other.txt`. The 8-row
build did not start (Permission denied) and was not repeated.

Built with Open Watcom, from a folder holding `d3d_raster.[ch]` and
`d3d_soft_queue.[ch]`:

    wcl386 -bt=nt -zq -ox -5r -i=<repo>\include -i=. bench.c d3d_soft_queue.c d3d_raster.c
