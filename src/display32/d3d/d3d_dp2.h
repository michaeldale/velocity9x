/*
 * The DrawPrimitives2 command stream, walked.
 *
 * DrawPrimitives2 is the DirectX 6 driver interface (DDI 6): one call hands
 * the driver a buffer of D3DHAL_DP2COMMAND records - render states, texture
 * stage states and primitives - and a separate pool of vertices those
 * primitives index into. A driver that publishes it through
 * GUID_D3DCallbacks3 is what the Direct3D 8 runtime needs before it will use
 * hardware at all: on the Rage XL (A8U4I5, 2026-10-06) DxDiag 9.0c skipped
 * its D3D8 test with "the display driver does not support it", and the GUID
 * table showed the runtime asking for GUID_D3DCallbacks3 and
 * GUID_ZPixelFormats and being declined
 * (docs\probe\a8u4i5-rage-xl-pci-2026-10-06\README.md).
 *
 * This file only walks. It knows the record layouts and nothing about what a
 * state means or how a triangle is drawn: the caller supplies a sink, the
 * same arrangement r3d uses, so all of it compiles on the host and is held
 * to tests\host\test_d3d_dp2.c.
 *
 * THE RECORD LAYOUTS are transcribed from the Windows SDK's d3dhal.h
 * (10.0.26100.0, um), which still carries the DirectX 7 DDK declarations;
 * the Windows 98 DDK predates DrawPrimitives2 and has none of them. Opcode
 * numbers are the D3DHAL_DP2OPERATION values. The low opcodes deliberately
 * equal the execute-buffer D3DOP_* numbers with the same payloads, which is
 * how the runtime passes an execute buffer through this interface
 * (D3DHALDP2_EXECUTEBUFFER).
 *
 * WHAT IS NOT PARSED IS HANDED BACK, never skipped. An opcode this walker
 * does not know stops the walk with V9X_DP2_UNPARSED and the offset of that
 * record; the caller reports D3DERR_COMMAND_UNPARSED and dwErrorOffset, and
 * the runtime parses the record itself. That is the interface's own
 * contract for execute-buffer instructions such as D3DOP_PROCESSVERTICES,
 * and skipping a record of unknown length is impossible anyway.
 *
 * EVERY LENGTH AND EVERY INDEX IS CHECKED before it is used, the same
 * memory-safety boundary as the DX5 indexed path in d3d_core.c: the counts
 * are WORDs from the application's side of the runtime, and a trusted one is
 * an arbitrary read past either buffer.
 */
#ifndef VELOCITY9X_D3D_DP2_H
#define VELOCITY9X_D3D_DP2_H

#include "velocity9x/types.h"

/* D3DHAL_DP2OPERATION, d3dhal.h. Only the DirectX 6 set; later opcodes are
 * DirectX 7 and 8 records that a DDI 6 driver is never sent and that this
 * walker hands back unparsed if it is. */
#define V9X_DP2OP_POINTS                1ul
#define V9X_DP2OP_INDEXEDLINELIST       2ul
#define V9X_DP2OP_INDEXEDTRIANGLELIST   3ul
#define V9X_DP2OP_RENDERSTATE           8ul
#define V9X_DP2OP_LINELIST             15ul
#define V9X_DP2OP_LINESTRIP            16ul
#define V9X_DP2OP_INDEXEDLINESTRIP     17ul
#define V9X_DP2OP_TRIANGLELIST         18ul
#define V9X_DP2OP_TRIANGLESTRIP        19ul
#define V9X_DP2OP_INDEXEDTRIANGLESTRIP 20ul
#define V9X_DP2OP_TRIANGLEFAN          21ul
#define V9X_DP2OP_INDEXEDTRIANGLEFAN   22ul
#define V9X_DP2OP_TRIANGLEFAN_IMM      23ul
#define V9X_DP2OP_LINELIST_IMM         24ul
#define V9X_DP2OP_TEXTURESTAGESTATE    25ul
#define V9X_DP2OP_INDEXEDTRIANGLELIST2 26ul
#define V9X_DP2OP_INDEXEDLINELIST2     27ul
#define V9X_DP2OP_VIEWPORTINFO         28ul
#define V9X_DP2OP_WINFO                29ul
#define V9X_DP2OP_SETPALETTE           30ul
#define V9X_DP2OP_UPDATEPALETTE        31ul
#define V9X_DP2OP_ZRANGE               32ul
/* The DirectX 7 records (dh:909-1248; docs\specifications\
 * haswell-vertex-stage-tnl.md section 3). Walked only for a sink with a
 * dx7 callback - a DDI 7 driver object - and handed back otherwise. There
 * is no opcode 37. */
#define V9X_DP2OP_SETMATERIAL          33ul
#define V9X_DP2OP_SETLIGHT             34ul
#define V9X_DP2OP_CREATELIGHT          35ul
#define V9X_DP2OP_SETTRANSFORM         36ul
#define V9X_DP2OP_TEXBLT               38ul
#define V9X_DP2OP_STATESET             39ul
#define V9X_DP2OP_SETPRIORITY          40ul
#define V9X_DP2OP_SETRENDERTARGET      41ul
#define V9X_DP2OP_CLEAR                42ul
#define V9X_DP2OP_SETTEXLOD            43ul
#define V9X_DP2OP_SETCLIPPLANE         44ul

/* The DirectX 8 records (docs\specifications\ddi8-on-win9x.md section 5,
 * from the DDK's d3dhal.h). Walked only for a sink with a dx8 callback -
 * a DDI 8 driver object - and handed back otherwise. The two patch
 * records are always handed back: their caps are zero. */
#define V9X_DP2OP_CREATEVERTEXSHADER   45ul
#define V9X_DP2OP_DELETEVERTEXSHADER   46ul
#define V9X_DP2OP_SETVERTEXSHADER      47ul
#define V9X_DP2OP_SETVERTEXSHADERCONST 48ul
#define V9X_DP2OP_SETSTREAMSOURCE      49ul
#define V9X_DP2OP_SETSTREAMSOURCEUM    50ul
#define V9X_DP2OP_SETINDICES           51ul
#define V9X_DP2OP_DRAWPRIMITIVE        52ul
#define V9X_DP2OP_DRAWINDEXEDPRIMITIVE 53ul
#define V9X_DP2OP_CREATEPIXELSHADER    54ul
#define V9X_DP2OP_DELETEPIXELSHADER    55ul
#define V9X_DP2OP_SETPIXELSHADER       56ul
#define V9X_DP2OP_SETPIXELSHADERCONST  57ul
#define V9X_DP2OP_CLIPPEDTRIANGLEFAN   58ul
#define V9X_DP2OP_DRAWPRIMITIVE2       59ul
#define V9X_DP2OP_DRAWINDEXEDPRIMITIVE2 60ul
#define V9X_DP2OP_DRAWRECTPATCH        61ul
#define V9X_DP2OP_DRAWTRIPATCH         62ul
#define V9X_DP2OP_VOLUMEBLT            63ul
#define V9X_DP2OP_BUFFERBLT            64ul
#define V9X_DP2OP_MULTIPLYTRANSFORM    65ul
#define V9X_DP2OP_ADDDIRTYRECT         66ul
#define V9X_DP2OP_ADDDIRTYBOX          67ul

/* The DirectX 9 records (docs\specifications\ddi9-on-win9x.md section 5,
 * from the Windows SDK's um\d3dhal.h 952-975). Walked only for a sink with
 * a dx9 callback - a DDI 9 driver object - and handed back otherwise. 78
 * and 92 are unassigned; RESPONSECONTINUE 87 and RESPONSEQUERY 88 "can
 * come only from driver" and are always handed back. */
#define V9X_DP2OP_CREATEVERTEXSHADERDECL 71ul
#define V9X_DP2OP_DELETEVERTEXSHADERDECL 72ul
#define V9X_DP2OP_SETVERTEXSHADERDECL  73ul
#define V9X_DP2OP_CREATEVERTEXSHADERFUNC 74ul
#define V9X_DP2OP_DELETEVERTEXSHADERFUNC 75ul
#define V9X_DP2OP_SETVERTEXSHADERFUNC  76ul
#define V9X_DP2OP_SETVERTEXSHADERCONSTI 77ul
#define V9X_DP2OP_SETSCISSORRECT       79ul
#define V9X_DP2OP_SETSTREAMSOURCE2     80ul
#define V9X_DP2OP_BLT                  81ul
#define V9X_DP2OP_COLORFILL            82ul
#define V9X_DP2OP_SETVERTEXSHADERCONSTB 83ul
#define V9X_DP2OP_CREATEQUERY          84ul
#define V9X_DP2OP_SETRENDERTARGET2     85ul
#define V9X_DP2OP_SETDEPTHSTENCIL      86ul
#define V9X_DP2OP_RESPONSECONTINUE     87ul
#define V9X_DP2OP_RESPONSEQUERY        88ul
#define V9X_DP2OP_GENERATEMIPSUBLEVELS 89ul
#define V9X_DP2OP_DELETEQUERY          90ul
#define V9X_DP2OP_ISSUEQUERY           91ul
#define V9X_DP2OP_SETPIXELSHADERCONSTI 93ul
#define V9X_DP2OP_SETPIXELSHADERCONSTB 94ul
#define V9X_DP2OP_SETSTREAMSOURCEFREQ  95ul
#define V9X_DP2OP_SURFACEBLT           96ul

/* D3DPRIMITIVETYPE, the DirectX 8 draw records' primType. */
#define V9X_D3DPT_POINTLIST     1ul
#define V9X_D3DPT_LINELIST      2ul
#define V9X_D3DPT_LINESTRIP     3ul
#define V9X_D3DPT_TRIANGLELIST  4ul
#define V9X_D3DPT_TRIANGLESTRIP 5ul
#define V9X_D3DPT_TRIANGLEFAN   6ul

/* D3DHAL_DP2SETLIGHT.dwDataType: the entry is followed by a D3DLIGHT7. */
#define V9X_DP2_SETLIGHT_DATA          2ul
#define V9X_DP2_LIGHT7_BYTES         104ul

/* How a walk ended. */
#define V9X_DP2_OK        0ul  /* every record consumed                      */
#define V9X_DP2_UNPARSED  1ul  /* an opcode this walker does not parse       */
#define V9X_DP2_MALFORMED 2ul  /* a length or an index outside its buffer    */

/*
 * What the walker hands its caller. Vertex arguments point into the vertex
 * pool (or, for the _IMM records, into the command buffer) at a vertex of
 * the stream's stride; the walker has checked that every one lies inside its
 * buffer. A list or fan pointer is the first of a contiguous run.
 *
 * Triangles keep Direct3D's winding: a strip's odd triangles arrive with
 * their first two vertices swapped, the same rule as the DX5 indexed path,
 * so that back-face culling sees one winding for the whole strip.
 */
typedef struct v9x_dp2_sink {
    void *user;
    void (*render_state)(void *user, v9x_u32 state, v9x_u32 value);
    void (*stage_state)(void *user, v9x_u32 stage, v9x_u32 state,
                        v9x_u32 value);
    void (*list)(void *user, const v9x_u8 *first, v9x_u32 triangles);
    void (*fan)(void *user, const v9x_u8 *first, v9x_u32 vertices);
    void (*triangle)(void *user, const v9x_u8 *a, const v9x_u8 *b,
                     const v9x_u8 *c);
    /* Optional, may be null: points and lines, one call each. With these
     * null the records are consumed and counted as undrawn. */
    void (*point)(void *user, const v9x_u8 *v);
    void (*line)(void *user, const v9x_u8 *a, const v9x_u8 *b);
    /* Optional, may be null: every record consumed, after the callbacks
     * above, with its payload and payload length. For instruments. */
    void (*record)(void *user, v9x_u32 op, v9x_u32 count,
                   const v9x_u8 *payload, v9x_u32 bytes);
    /* Optional, may be null: an INDEXEDTRIANGLELIST2 whole - its start
     * vertex `base`, the pool address of that vertex, and `triangles`
     * triples of little-endian index words relative to it, every one
     * already checked inside the pool. Non-zero when the sink drew it;
     * zero and the walker expands it into triangle calls as it would with
     * no such sink. */
    int (*indexed_list)(void *user, const v9x_u8 *first, v9x_u32 base,
                        const v9x_u8 *indices, v9x_u32 triangles);
    /* Optional, may be null: a DirectX 7 record (V9X_DP2OP_SETMATERIAL to
     * V9X_DP2OP_SETCLIPPLANE) whole, its length checked inside the
     * buffer. Non-zero when the sink consumed it; zero, or no sink, and
     * the walk stops with V9X_DP2_UNPARSED there, as for any opcode it
     * does not know. VIEWPORTINFO and ZRANGE are shown to it too (for the
     * T&L device), and are consumed whatever it answers. */
    int (*dx7)(void *user, v9x_u32 op, v9x_u32 count, const v9x_u8 *payload,
               v9x_u32 bytes);
    /* Optional, may be null: a DirectX 8 record (V9X_DP2OP_CREATEVERTEX-
     * SHADER to V9X_DP2OP_ADDDIRTYBOX, but the patches) whole, its length
     * checked inside the buffer: each entry's fixed part, and for the
     * shader and constant records the code or constants that follow it.
     * The draws name streams the walker cannot see; the sink resolves them
     * and draws through v9x_dp2_draw. Non-zero when consumed; zero, or no
     * sink, stops the walk with V9X_DP2_UNPARSED there. */
    int (*dx8)(void *user, v9x_u32 op, v9x_u32 count, const v9x_u8 *payload,
               v9x_u32 bytes);
    /* Optional, may be null: a DirectX 9 record (V9X_DP2OP_CREATEVERTEX-
     * SHADERDECL to V9X_DP2OP_SURFACEBLT, but the responses) whole, its
     * length checked inside the buffer: each entry's fixed part, and for
     * the declaration, function and integer and boolean constant records
     * what follows it. Non-zero when consumed; zero, or no sink, stops the
     * walk with V9X_DP2_UNPARSED there. */
    int (*dx9)(void *user, v9x_u32 op, v9x_u32 count, const v9x_u8 *payload,
               v9x_u32 bytes);
    /* Optional, may be null: offered each state record (render and stage
     * states, VIEWPORTINFO, WINFO, ZRANGE, and the DirectX 7 and 8
     * records) whole, header included and its length checked, before it
     * is applied. Non-zero when the sink kept it instead: a state block
     * being recorded (d3d_sblock.h). The record is then consumed and not
     * handed to the other callbacks. */
    int (*hold)(void *user, v9x_u32 op, const v9x_u8 *record,
                v9x_u32 bytes);
} V9X_DP2_SINK;

typedef struct v9x_dp2_stream {
    const v9x_u8 *commands;      /* the first record                  */
    v9x_u32 command_bytes;       /* bytes of records from there        */
    const v9x_u8 *vertices;      /* vertex 0 of the pool               */
    v9x_u32 vertex_count;        /* vertices in the pool               */
    v9x_u32 vertex_stride;       /* bytes per vertex, pool and _IMM    */
} V9X_DP2_STREAM;

typedef struct v9x_dp2_result {
    v9x_u32 status;              /* V9X_DP2_*                          */
    v9x_u32 stop_offset;         /* bytes from commands to the record
                                    that stopped the walk, or to the end */
    v9x_u32 stop_op;             /* that record's opcode               */
    v9x_u32 records;             /* records consumed                   */
    v9x_u32 triangles;           /* triangles handed to the sink       */
    v9x_u32 states;              /* render states handed over          */
    v9x_u32 stage_states;        /* texture stage states handed over   */
    /* Records parsed and consumed but not drawn: points and lines when
     * the sink takes none, and the palette records. */
    v9x_u32 undrawn;
    /* Points and lines handed to the sink. */
    v9x_u32 points;
    v9x_u32 lines;
    /* One bit per opcode below 64 that was consumed. */
    v9x_u32 ops_seen[2];
} V9X_DP2_RESULT;

void v9x_dp2_walk(const V9X_DP2_STREAM *stream, const V9X_DP2_SINK *sink,
                  V9X_DP2_RESULT *result);

/*
 * One DirectX 8 draw from a stream, into the same sink calls the walker
 * makes: what DRAWPRIMITIVE, DRAWINDEXEDPRIMITIVE, their "2" forms and
 * CLIPPEDTRIANGLEFAN become once the sink has turned their stream and
 * index handles into memory.
 *
 * Vertex number n is vertices + n * vertex_stride, and must be below
 * vertex_count. Without indices the draw takes vertex numbers first,
 * first + 1, ... With indices, it takes indices first, first + 1, ...
 * (index_bytes 2 or 4, index_count of them from `indices`), each plus
 * `base`, which may be negative (BaseVertexIndex). Every vertex number is
 * checked before anything is drawn, so a bad draw draws nothing and
 * answers V9X_DP2_MALFORMED; otherwise V9X_DP2_OK. Triangles keep the
 * walker's winding rule for strips; points and lines go to the sink's
 * point and line, or are counted undrawn without them. result's counts
 * are added to, not reset.
 */
typedef struct v9x_dp2_draw {
    v9x_u32 primitive;           /* V9X_D3DPT_*                         */
    v9x_u32 count;               /* primitives                          */
    const v9x_u8 *vertices;      /* vertex number 0                     */
    v9x_u32 vertex_count;
    v9x_u32 vertex_stride;
    v9x_u32 first;               /* first vertex, or first index        */
    v9x_s32 base;                /* added to every index                */
    const v9x_u8 *indices;       /* null for a draw without indices     */
    v9x_u32 index_count;
    v9x_u32 index_bytes;         /* 2 or 4                              */
} V9X_DP2_DRAW;

/* Set by v9x_dp2_draw only while its indexed_list sink runs, null
 * otherwise: the address of the 16-bit list handed over, when the draw's
 * one validation pass found its smallest and largest index, so the sink
 * need not scan it again. */
extern const v9x_u8 *v9x_dp2_range_of;
extern v9x_u32 v9x_dp2_range_low;
extern v9x_u32 v9x_dp2_range_high;

v9x_u32 v9x_dp2_draw(const V9X_DP2_DRAW *draw, const V9X_DP2_SINK *sink,
                     V9X_DP2_RESULT *result);

/*
 * A draw's vertices from a negative base vertex offset in bytes
 * (DRAWINDEXEDPRIMITIVE2's BaseVertexOffset, ddi8-on-win9x.md), whether or
 * not it is whole vertices. Vertex i is at stream + offset + i x stride;
 * with offset = -k x stride + r, 0 <= r < stride, that is
 * (stream + r) + (i - k) x stride. So vertices is stream + r, base -k and
 * vertex_count the whole vertices from there, which v9x_dp2_draw then
 * bounds-checks as for any negative base. Uses draw->vertex_stride. 0, and
 * draw untouched, for a stride of 0, an offset not below 0, or a stream
 * shorter than r.
 */
int v9x_dp2_negative_base(V9X_DP2_DRAW *draw, const v9x_u8 *stream,
                          v9x_u32 stream_bytes, v9x_s32 offset);

/*
 * The FVF code a DirectX 9 vertex declaration (CREATEVERTEXSHADERDECL's
 * count D3DVERTEXELEMENT9s at elements, 8 bytes each: WORD stream, WORD
 * offset, BYTE type, method, usage, usage index; d3d9types.h 294-301)
 * describes, into *fvf; 0 when it describes none. With software vertex
 * processing the runtime turns SetFVF into such a declaration and sets it
 * in place of the FVF (the 4570, boot 350: POSITIONT FLOAT4 at 0, COLOR
 * D3DCOLOR at 16 for XYZRHW | DIFFUSE). Taken: stream 0 only, the
 * elements in FVF order at the offsets an FVF packs them to - POSITIONT
 * FLOAT4 or POSITION FLOAT3, NORMAL FLOAT3, PSIZE FLOAT1, COLOR 0 and 1
 * D3DCOLOR, TEXCOORD 0.. FLOAT1-4 - with the default method. An element
 * with stream FFh ends the list.
 */
int v9x_dp2_decl_fvf(const v9x_u8 *elements, v9x_u32 count, v9x_u32 *fvf);

/*
 * Flexible vertex formats (dwVertexType), turned into the D3DTLVERTEX the
 * engines draw.
 *
 * A driver that reports dwFVFCaps zero is held to D3DFVF_TLVERTEX, and the
 * Direct3D 8 runtime will not use such a driver at all: d3d8.dll
 * 4.09.0000.0904 audits the legacy caps (0x40f6d0) and, finding FVFCaps
 * zero, cuts every format's operations down to display-mode only, so
 * GetDeviceCaps answers D3DERR_NOTAVAILABLE (0x8876086A, GitHub issue 2).
 * With one texture coordinate set reported, the runtime sends whatever
 * pre-transformed layout the application declared: XYZRHW always, then
 * DIFFUSE, SPECULAR and coordinate sets only if present.
 *
 * Only XYZRHW positions are taken, as no engine here transforms. A missing
 * diffuse is opaque white and a missing specular black with a fog factor of
 * one (no fog), which is what the runtime's own rasteriser assumes; missing
 * coordinates are zero. Of the coordinate sets only the first is kept.
 */
#define V9X_DP2_FVF_ABSENT 0xfffffffful

typedef struct v9x_dp2_fvf {
    v9x_u32 stride;              /* bytes per vertex                   */
    v9x_u32 diffuse;             /* byte offsets, or V9X_DP2_FVF_ABSENT */
    v9x_u32 specular;
    v9x_u32 tex0;
    v9x_u32 tex0_floats;         /* 1 to 4 when tex0 is present        */
    /* Every coordinate set, for a stage's TEXCOORDINDEX: tex[i] the byte
     * offset of set i, tex_floats[i] its float count, tex_sets how many.
     * From a declaration a set below tex_sets may be ABSENT. */
    v9x_u32 tex_sets;
    v9x_u32 tex[8];
    v9x_u32 tex_floats[8];
    /* What only a declaration can say (v9x_dp2_decl_layout): a colour of
     * 1 to 4 floats rather than a D3DCOLOR (0, an FVF's). And a separate
     * fog value, a declaration's or D3DFVF_FOG's (v9x_dp2_fvf_fog). Read
     * colours through v9x_dp2_fvf_color. */
    v9x_u32 diffuse_floats;
    v9x_u32 specular_floats;
    v9x_u32 fog;
    /* The point size, PSIZE FLOAT1: DirectX 8's D3DFVF_PSIZE (20h, the
     * bit DX6 called RESERVED1, after the position) or a declaration's
     * element; ABSENT without one (slice 5f6). */
    v9x_u32 psize;
} V9X_DP2_FVF;

/* Fill layout for fvf; 0 when this driver cannot draw the format. */
int v9x_dp2_fvf_layout(v9x_u32 fvf, V9X_DP2_FVF *layout);

/* A vertex's separate fog value (D3DFVF_FOG or a declaration's FOG
 * element), as sent; 0 when the layout has none. The fixed-function paths
 * carry it as the specular alpha, which is where Direct3D's own TL
 * vertex keeps the fog factor. */
int v9x_dp2_fvf_fog(const V9X_DP2_FVF *layout, const v9x_u8 *source,
                    float *fog);

/*
 * Fill layout from count D3DVERTEXELEMENT9s (an end marker stops the
 * list), for a declaration no FVF describes; 0 when this driver cannot
 * draw it. What software vertex processing sends for a vs_3_0 (measured,
 * docs\decisions\2026-12-06-sm3-swvp-measurement.md): POSITIONT FLOAT4,
 * then each output as a FLOAT4 under its semantic. Taken: stream 0,
 * method DEFAULT, DWORD offsets; POSITIONT FLOAT4 at offset 0 (every
 * reader takes x y z rhw from there); COLOR0-1 as D3DCOLOR or FLOAT1-4;
 * TEXCOORD0-7 as FLOAT1-4, any of them, once; FOG FLOAT1; PSIZE FLOAT1,
 * read by nothing. Anything else (an untransformed position, NORMAL,
 * TANGENT, another type) is refused. The stride is the end of the last
 * element.
 */
int v9x_dp2_decl_layout(const v9x_u8 *elements, v9x_u32 count,
                        V9X_DP2_FVF *layout);

/* Colour `which` (0 diffuse, 1 specular) of one vertex as r g b a: a
 * D3DCOLOR by its bytes over 255, a float colour as read, FLOAT1-3
 * filled out with 0 and an alpha of 1 (D3DDECLTYPE's defaults). 0 when
 * the vertex has none, out untouched. */
int v9x_dp2_fvf_color(const V9X_DP2_FVF *layout, v9x_u32 which,
                      const v9x_u8 *source, float out[4]);

/* One vertex of layout as a D3DTLVERTEX, its coordinates taken from set
 * `set` (a stage's TEXCOORDINDEX); a set the vertex lacks reads set 0.
 * v9x_dp2_fvf_convert is this with set 0. */
void v9x_dp2_fvf_convert_set(const V9X_DP2_FVF *layout, v9x_u32 set,
                             const v9x_u8 *source, v9x_u8 *tlvertex);

/* Set `set`'s u and v alone, as the 8 bytes of two floats, by the same
 * rule: a set the vertex lacks reads set 0, a one-float set has v 0, and
 * a vertex with no set gives both 0. A second texture stage's pair. */
void v9x_dp2_fvf_texcoords(const V9X_DP2_FVF *layout, v9x_u32 set,
                           const v9x_u8 *source, v9x_u8 *pair);

/* D3DTSS_TEXTURETRANSFORMFLAGS: the count in the low byte, PROJECTED. */
#define V9X_DP2_TTFF_COUNT_MASK  0xfful
#define V9X_DP2_TTFF_PROJECTED   0x100ul

/*
 * A projected stage's pair: when `ttff` says PROJECTED with a count of 2
 * to 4 and set `set` (by the readers' rule) carries that many floats,
 * uv[0] and uv[1] are divided by the set's element count - 1, as the
 * rasteriser of a projected stage does. Anything else, or a divisor of
 * zero, leaves uv as given.
 *
 * Per vertex, not per pixel: exact when the divisor is constant across a
 * triangle, close where it varies slowly. The exact form needs an engine
 * that interpolates the divisor and divides per pixel, which no
 * fixed-function path here does.
 */
void v9x_dp2_fvf_project(const V9X_DP2_FVF *layout, v9x_u32 set,
                         v9x_u32 ttff, const v9x_u8 *source, float *uv);

/* Whether the layout is D3DTLVERTEX itself, so no copy is needed. */
int v9x_dp2_fvf_is_tlvertex(const V9X_DP2_FVF *layout);

/* One vertex of layout at source into the 32 bytes of a D3DTLVERTEX. */
void v9x_dp2_fvf_convert(const V9X_DP2_FVF *layout, const v9x_u8 *source,
                         v9x_u8 *tlvertex);

/*
 * Points and lines as triangles, for engines that draw nothing else.
 *
 * A DirectX 6 point is one pixel and a line one pixel wide, whatever the
 * point size (DDI 6 has no point sprites). A line becomes a quad from a to
 * b one pixel deep across its minor axis, from the line to one pixel past
 * it, and a point the unit square from its position to one pixel past. Not
 * half a pixel either side: the engines sample at the pixel centre plus
 * half a pixel, so a quad centred on row 150 lit row 149 on the Rage XL
 * (2026-10-07, tools\diag\dp2_repro_win32.c), while [c, c + 1) holds both
 * c and c + 0.5 and lands on the same row under either convention. The
 * core's half-pixel move of Direct3D's vertices for an engine that samples
 * at x + 0.5 (d3d_core.c, v9x_d3d_centre) makes it [c + 0.5, c + 1.5),
 * which still holds pixel c's centre and not c + 1's. The
 * major axis keeps a and b, so the last pixel is left out as Direct3D
 * does. Every output vertex is a copy of a
 * D3DTLVERTEX (32 bytes) with only sx or sy moved, and both triangles of a
 * line start on a copy of a, so flat shading takes a's colour as Direct3D
 * does. Each returns the triangles written to out (6 vertices of room): 2,
 * or 0 for a line of no length.
 */
v9x_u32 v9x_dp2_line_quad(const v9x_u8 *a, const v9x_u8 *b, v9x_u8 *out);
v9x_u32 v9x_dp2_point_quad(const v9x_u8 *v, v9x_u8 *out);

/*
 * Slice 5f6 of docs\plans\directx9c-shader-model-3.md: points of a size.
 *
 * v9x_dp2_point_size: a point's side in pixels. The vertex's PSIZE where
 * layout places one (layout->psize), else size, D3DRS_POINTSIZE; then at
 * least minimum and at most maximum (POINTSIZE_MIN and _MAX) and limit
 * (the MaxPointSize claimed). One for a side that is not finite or not
 * above 0.
 *
 * v9x_dp2_sized_point_quad: the square of side size centred on the
 * 32-byte vertex v, as two triangles into out (6 vertices), corners in
 * v9x_dp2_point_quad's order. With sprite (D3DRS_POINTSPRITEENABLE) the
 * corners' tu tv run 0 to 1 across it, left to right and top to bottom;
 * without, they keep v's. A side of 1 or less and no sprite is
 * v9x_dp2_point_quad's unit square, unchanged. Returns 2.
 *
 * v9x_dp2_point_corner: corner (0-5) of that square as u and v, 0 or 1:
 * its sprite coordinates, and its place (centre + (u - 0.5) x size).
 */
float v9x_dp2_point_size(const V9X_DP2_FVF *layout, const v9x_u8 *vertex,
                         float size, float minimum, float maximum,
                         float limit);
v9x_u32 v9x_dp2_sized_point_quad(const v9x_u8 *v, float size, int sprite,
                                 v9x_u8 *out);
void v9x_dp2_point_corner(v9x_u32 corner, float *u, float *v);

#endif
