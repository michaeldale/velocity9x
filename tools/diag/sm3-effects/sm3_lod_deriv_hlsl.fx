// Shader Model 3.0 derivatives, explicit levels and v#[aL], in HLSL, for
// V9XD9's Sm3LodDeriv row and EffectEdit (DirectX SDK Summer 2004).
// docs\plans\directx9c-shader-model-3.md's PS 3.0 step, slice 5d;
// README.md here.
//
// Each check against a value known without the feature:
//
// - dsx/dsy: of vPos (dsx x 1, dsy y 1, dsx y 0) and of the interpolated
//   position, whose step is 2 / Size a pixel, down for y.
// - v#[aL]: a [loop] over the input array t[4] (TEXCOORD0-3, which the VS
//   sets to 1, 2, 3, 4 in x) sums 10; fxc emits loop aL, i0 and v0[aL].
// - texldl: tex2Dlod at level 2 of Levels, an 8 x 8 texture whose level
//   k is red k / 4 (the application fills it), reads red 0.5.
// - texldd: tex2Dgrad with gradients 0.25 (two texels a pixel, level 1)
//   reads red 0.25.
//
// It draws, the first failure in this order winning: red the
// derivatives, blue the v#[aL] sum, yellow texldl (its red read in blue),
// magenta texldd (its red read in green), green
// all right. Levels needs point filtering with MipFilter Point.

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
float    Size = 64;
int      Count = 4;
sampler2D Levels = sampler_state
{
    MinFilter = Point;
    MagFilter = Point;
    MipFilter = Point;
};

struct VS_OUT
{
    float4 pos  : POSITION;
    float4 t[4] : TEXCOORD0;
    float3 obj  : TEXCOORD4;
};

VS_OUT VS(float4 pos : POSITION)
{
    VS_OUT o;

    o.pos = mul(pos, WorldViewProj);
    o.t[0] = float4(1, 0, 0, 0);
    o.t[1] = float4(2, 0, 0, 0);
    o.t[2] = float4(3, 0, 0, 0);
    o.t[3] = float4(4, 0, 0, 0);
    o.obj = pos.xyz;
    return o;
}

float4 PS(float4 t[4] : TEXCOORD0, float3 obj : TEXCOORD4,
          float2 vpos : VPOS) : COLOR
{
    float step = 2 / Size;
    float sum = 0;
    int i;
    float4 lod;
    float4 grad;

    if (abs(ddx(vpos.x) - 1) > 0.01 || abs(ddy(vpos.y) - 1) > 0.01 ||
        abs(ddx(vpos.y)) > 0.01 || abs(ddx(obj.x) - step) > 0.001 ||
        abs(ddy(obj.y) + step) > 0.001) {
        return float4(1, 0, 0, 1);
    }
    [loop] for (i = 0; i < Count; i++) {
        sum += t[i].x;
    }
    if (abs(sum - 10) > 0.01) {
        return float4(0, 0, 1, 1);
    }
    lod = tex2Dlod(Levels, float4(0.5, 0.5, 0, 2));
    if (abs(lod.r - 0.5) > 0.05) {
        return float4(1, 1, lod.r, 1);
    }
    grad = tex2Dgrad(Levels, float2(0.5, 0.5), float2(0.25, 0),
                     float2(0, 0.25));
    if (abs(grad.r - 0.25) > 0.05) {
        return float4(1, grad.r, 1, 1);
    }
    return float4(0, 1, 0, 1);
}

technique LodDerivHlsl
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader = compile ps_3_0 PS();
    }
}
