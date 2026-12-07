// Shader Model 3.0 explicit-LOD and gradient lookups (texldl, texldd),
// for EffectEdit (DirectX SDK Summer 2004). README.md here.
//
// Levels is a procedural 64x64 A8R8G8B8 texture with its full mip chain
// (EffectEdit fills it with D3DXFillTextureTX). The texture shader gets
// each texel's size, 2^k / 64 at level k, so level k's red is 2^(k - 6)
// (1/64 to 1), green 0.5, blue 1 - red. Point filtering, point mips.
//
// Seven bands up the sphere pick k = 0 to 6. In each, tex2Dlod at LOD k
// and tex2Dgrad with gradients (2^k / 64, 0) and (0, 2^k / 64), which
// also select level k, must read level k's colour:
//
//   green    both right (brighter for higher k)
//   red      tex2Dlod wrong
//   blue     tex2Dgrad wrong
//   magenta  both wrong

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
DWORD    BCLR          = 0xff202020;

texture Levels
<
    string function = "MakeLevels";
    int width = 64;
    int height = 64;
>;

sampler PointLevels = sampler_state
{
    Texture   = <Levels>;
    MinFilter = POINT;
    MagFilter = POINT;
    MipFilter = POINT;
    AddressU  = CLAMP;
    AddressV  = CLAMP;
};

float4 MakeLevels(float2 Pos : POSITION, float2 PSize : PSIZE) : COLOR
{
    return float4(PSize.x, 0.5, 1 - PSize.x, 1);
}

struct VS_OUT
{
    float4 pos : POSITION;
    float3 obj : TEXCOORD0;
};

VS_OUT VS(float4 pos : POSITION)
{
    VS_OUT o;

    o.pos = mul(pos, WorldViewProj);
    o.obj = pos.xyz;
    return o;
}

float4 PS(float3 obj : TEXCOORD0) : COLOR
{
    float k = floor(saturate(obj.y * 0.5 + 0.5) * 6.99);   // 0 to 6
    float2 uv = obj.xz * 0.5 + 0.5;
    float want = exp2(k - 6);
    float size = exp2(k) / 64;
    float4 lod = tex2Dlod(PointLevels, float4(uv, 0, k));
    float4 grad = tex2Dgrad(PointLevels, uv, float2(size, 0),
                            float2(0, size));
    bool lod_ok = abs(lod.r - want) < 0.006 && abs(lod.g - 0.5) < 0.01;
    bool grad_ok = abs(grad.r - want) < 0.006 && abs(grad.g - 0.5) < 0.01;
    float3 colour;

    if (!lod_ok && !grad_ok) {
        colour = float3(1, 0, 1);
    } else if (!lod_ok) {
        colour = float3(1, 0, 0);
    } else if (!grad_ok) {
        colour = float3(0, 0, 1);
    } else {
        colour = float3(0, 0.5 + 0.5 * k / 6, 0);
    }
    return float4(colour, 1);
}

technique TexLod
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader  = compile ps_3_0 PS();
    }
}
