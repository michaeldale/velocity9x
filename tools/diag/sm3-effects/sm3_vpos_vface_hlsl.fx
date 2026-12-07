// Shader Model 3.0 vPos and vFace in HLSL, for V9XD9's Sm3VposVface row
// and EffectEdit (DirectX SDK Summer 2004). docs\plans\directx9c-shader-
// model-3.md's PS 3.0 step, slice 5c; README.md here.
//
// sm3_vpos_vface.fx checks the same registers with dsx/dsy and texkill
// (slice 5d's instructions). This one needs nothing past vPos and vFace,
// so it can say which of the two is wrong on its own:
//
// - vPos against the pixel its interpolated position names. Direct3D 9
//   puts pixel i's centre on screen i and maps clip x -1..1 onto 0..Size,
//   so at the centre (x / 2 + 1 / 2) Size is i, and vPos.x is i (y the
//   same, flipped). Wrong by more than a quarter pixel: red, with green
//   and blue the x and y errors (0.5 reads 80h), so a half-pixel centre
//   offset shows as FF8080.
// - vFace's sign: green for a front face, blue for a back one. A front
//   face is clockwise on the screen.
//
// Size, c0, is the target in pixels; V9XD9 draws to 64 x 64.

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
float2   Size = float2(64, 64);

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

float4 PS(float3 obj : TEXCOORD0, float2 vpos : VPOS,
          float face : VFACE) : COLOR
{
    float2 want = float2(obj.x * 0.5 + 0.5, 0.5 - obj.y * 0.5) * Size;
    float2 error = abs(vpos - want);

    if (max(error.x, error.y) > 0.25) {
        return float4(1, saturate(error.x), saturate(error.y), 1);
    }
    return face > 0 ? float4(0, 1, 0, 1) : float4(0, 0, 1, 1);
}

technique VposVfaceHlsl
{
    pass P0
    {
        CullMode = None;
        VertexShader = compile vs_3_0 VS();
        PixelShader = compile ps_3_0 PS();
    }
}
