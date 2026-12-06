// Shader Model 3.0 vPos, vFace and derivatives, for EffectEdit (DirectX
// SDK Summer 2004). README.md here.
//
// Drawn with culling off and a cap cut from the sphere (texkill), so
// both its outside and, through the hole, its inside show.
//
// vFace (ps_3_0 registers page: positive faces the camera) is checked
// against the geometry: a face is front-facing when its normal points
// towards the camera. Near the silhouette, where that dot product is
// small, the pixel is grey and not judged.
//
// vPos (the pixel's position on the target) is checked against the
// interpolated clip position: ndc = clip.xy / clip.w is linear on the
// screen, so ddx(ndc.x) = 2 / width and ddy(ndc.y) = -2 / height, and
// the pixel's x is (ndc.x + 1) / ddx(ndc.x), its y (ndc.y - 1) /
// ddy(ndc.y). That also tests dsx and dsy. Within 0.75 pixel, so a half-
// pixel convention difference passes; a flipped or scaled vPos does not.
//
//   green    outside face, both right; cyan-green inside face, both right
//   red      vFace wrong
//   yellow   vFace right, vPos wrong
//   grey     at the silhouette
//
// Every colour is modulated by an 8-pixel screen checkerboard from vPos:
// the squares must stay fixed on the screen while the sphere turns.

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
float4x4 World         : WORLD;
float4   CameraPos     : CAMERAPOSITION;
DWORD    BCLR          = 0xff202020;

struct VS_OUT
{
    float4 pos    : POSITION;
    float4 clippos : TEXCOORD0;
    float3 wpos   : TEXCOORD1;
    float3 wnorm  : TEXCOORD2;
    float3 obj    : TEXCOORD3;
};

VS_OUT VS(float4 pos : POSITION, float3 normal : NORMAL)
{
    VS_OUT o;

    o.pos = mul(pos, WorldViewProj);
    o.clippos = o.pos;
    o.wpos = mul(pos, World).xyz;
    o.wnorm = mul(normal, (float3x3)World);
    o.obj = pos.xyz;
    return o;
}

float4 PS(VS_OUT v, float2 vpos : VPOS, float face : VFACE) : COLOR
{
    float2 ndc = v.clippos.xy / v.clippos.w;
    float dx = ddx(ndc.x);
    float dy = ddy(ndc.y);
    float2 want = float2((ndc.x + 1) / dx, (ndc.y - 1) / dy);
    float3 toward = CameraPos.xyz - v.wpos;
    float facing = dot(normalize(v.wnorm), normalize(toward));
    float checker = fmod(floor(vpos.x / 8) + floor(vpos.y / 8), 2);
    float shade = 0.6 + 0.4 * checker;
    float3 colour;

    clip(v.obj.z + 0.85);       // a cap nearest the camera, cut away

    if (abs(facing) < 0.08) {
        colour = float3(0.5, 0.5, 0.5);
    } else if ((face > 0) != (facing > 0)) {
        colour = float3(1, 0, 0);
    } else if (any(abs(vpos - want) > 0.75)) {
        colour = float3(1, 1, 0);
    } else if (face > 0) {
        colour = float3(0, 1, 0);
    } else {
        colour = float3(0, 0.75, 0.55);
    }
    return float4(colour * shade, 1);
}

technique VposVface
{
    pass P0
    {
        CullMode     = NONE;
        VertexShader = compile vs_3_0 VS();
        PixelShader  = compile ps_3_0 PS();
    }
}
