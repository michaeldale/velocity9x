// Shader Model 3.0's high constants, c32-c223, in a short program, for
// V9XD9's Sm3Constants row and EffectEdit (DirectX SDK Summer 2004).
// docs\plans\directx9c-shader-model-3.md's PS 3.0 step, slice 5e;
// README.md here.
//
// sm3_constants.fx reads all 224 registers, about 234 instructions, which
// the driver held no program of until the 512-slot storage. This one reads
// every fifth, c0, c5, ... c220, and c223, 46 registers, with the
// application setting them all:
//
//   Table[i] = (i, 0, 0, 1) for i 0 to 222, Table[223] = (0.001, 0, 0, 1)
//
// Each read is multiplied by one, the vertex's w, which the compiler
// cannot know, so the sum stays in the pixel shader (sm3_constants.fx
// says why). The x's of c0, c5, ... c220 sum to 5 x 44 x 45 / 2 = 4950;
// c223 checks the last register on its own.
//
//   green    right
//   red      the sum wrong (green and blue: how far, over 256)
//   blue     the sum right, c223 wrong

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
float4   Table[224] : register(c0);

struct VS_OUT
{
    float4 pos : POSITION;
    float  one : TEXCOORD0;
};

VS_OUT VS(float4 pos : POSITION)
{
    VS_OUT o;

    o.pos = mul(pos, WorldViewProj);
    o.one = pos.w;
    return o;
}

float4 PS(float one : TEXCOORD0) : COLOR
{
    float sum = 0;
    float off;
    int i;

    [unroll] for (i = 0; i <= 220; i += 5) {
        sum += Table[i].x * one;
    }
    off = abs(sum - 4950);
    if (off > 0.5) {
        return float4(1, saturate(off / 256), saturate(off / 65536), 1);
    }
    if (abs(Table[223].x * one - 0.001) > 0.0001) {
        return float4(0, 0, 1, 1);
    }
    return float4(0, 1, 0, 1);
}

technique HighConstants
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader = compile ps_3_0 PS();
    }
}
