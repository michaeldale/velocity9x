// Shader Model 3.0 vertex outputs into pixel inputs, for EffectEdit
// (DirectX SDK Summer 2004). README.md here.
//
// vs_3_0 writes ten outputs besides the position: TEXCOORD0-7 and
// COLOR0-1, as many as ps_3_0 reads (v0-v9), matched by semantic. Each
// holds a constant per draw, so interpolation must deliver it exactly;
// the texture coordinates use values a colour could not carry
// (negative, above 1). Under software vertex processing the runtime
// does the vertex shader and hands the driver the results; this checks
// that each lands in the pixel input of the same semantic.
//
//   green    every input right
//   red      an input wrong: red's brightness gives the first wrong one,
//            (n + 1) / 10 for TEXCOORDn, 0.9 and 1.0 for COLOR0 and 1

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
DWORD    BCLR          = 0xff202020;

struct VS_OUT
{
    float4 pos : POSITION;
    float4 t0  : TEXCOORD0;
    float4 t1  : TEXCOORD1;
    float4 t2  : TEXCOORD2;
    float4 t3  : TEXCOORD3;
    float4 t4  : TEXCOORD4;
    float4 t5  : TEXCOORD5;
    float4 t6  : TEXCOORD6;
    float4 t7  : TEXCOORD7;
    float4 c0  : COLOR0;
    float4 c1  : COLOR1;
};

struct PS_IN
{
    float4 t0  : TEXCOORD0;
    float4 t1  : TEXCOORD1;
    float4 t2  : TEXCOORD2;
    float4 t3  : TEXCOORD3;
    float4 t4  : TEXCOORD4;
    float4 t5  : TEXCOORD5;
    float4 t6  : TEXCOORD6;
    float4 t7  : TEXCOORD7;
    float4 c0  : COLOR0;
    float4 c1  : COLOR1;
};

// Texture coordinate n's value: (n + 1, -(n + 1) / 2, n / 8, 3.5).
float4 expected(float n)
{
    return float4(n + 1, -(n + 1) * 0.5, n * 0.125, 3.5);
}

VS_OUT VS(float4 pos : POSITION)
{
    VS_OUT o;

    o.pos = mul(pos, WorldViewProj);
    o.t0 = expected(0);
    o.t1 = expected(1);
    o.t2 = expected(2);
    o.t3 = expected(3);
    o.t4 = expected(4);
    o.t5 = expected(5);
    o.t6 = expected(6);
    o.t7 = expected(7);
    o.c0 = float4(0.25, 0.5, 0.75, 1);
    o.c1 = float4(0.125, 0.375, 0.625, 0.875);
    return o;
}

bool wrong(float4 got, float4 want)
{
    return any(abs(got - want) > 0.002);
}

float4 PS(PS_IN v) : COLOR
{
    float bad = 0;

    if (wrong(v.c1, float4(0.125, 0.375, 0.625, 0.875))) bad = 1.0;
    if (wrong(v.c0, float4(0.25, 0.5, 0.75, 1)))         bad = 0.9;
    if (wrong(v.t7, expected(7)))                         bad = 0.8;
    if (wrong(v.t6, expected(6)))                         bad = 0.7;
    if (wrong(v.t5, expected(5)))                         bad = 0.6;
    if (wrong(v.t4, expected(4)))                         bad = 0.5;
    if (wrong(v.t3, expected(3)))                         bad = 0.4;
    if (wrong(v.t2, expected(2)))                         bad = 0.3;
    if (wrong(v.t1, expected(1)))                         bad = 0.2;
    if (wrong(v.t0, expected(0)))                         bad = 0.1;
    return bad > 0 ? float4(bad, 0, 0, 1) : float4(0, 1, 0, 1);
}

technique VsOutputs
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader  = compile ps_3_0 PS();
    }
}

// The same outputs read through ps_3_0's one relative addressing, the
// input registers by the loop counter (v0[aL], aL 0 to 7: TEXCOORD0-7).
// Their sum must be (36, -18, 3.5, 28). Assembly, so the loop and index
// are these whatever compiler EffectEdit carries. Green right, red wrong.
technique VsOutputsIndexed
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader = asm
        {
            ps_3_0
            def c0, 36, -18, 3.5, 28
            def c1, 0, 1, 0.01, 0
            defi i0, 8, 0, 1, 0
            dcl_texcoord0 v0
            dcl_texcoord1 v1
            dcl_texcoord2 v2
            dcl_texcoord3 v3
            dcl_texcoord4 v4
            dcl_texcoord5 v5
            dcl_texcoord6 v6
            dcl_texcoord7 v7

            mov r0, c1.x
            loop aL, i0
                add r0, r0, v0[aL]
            endloop
            add r0, r0, -c0
            max r1.x, r0_abs.x, r0_abs.y
            max r1.y, r0_abs.z, r0_abs.w
            max r1.x, r1.x, r1.y

            mov r2, c1.xyxy
            if_gt r1.x, c1.z
                mov r2, c1.yxxy
            endif
            mov oC0, r2
        };
    }
}
