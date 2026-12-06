// Shader Model 3.0 flow control, for EffectEdit (DirectX SDK Summer 2004).
// docs\plans\directx9c-shader-model-3.md's PS 3.0 step; README.md here.
//
// The pixel shader is assembly, so its instructions are these whatever
// compiler EffectEdit carries (an HLSL compiler is free to turn a loop
// into rep, an if into cmp, an index into a compare chain):
//
//   loop aL, i0     eight times (defi), broken per pixel by break_ge
//   if_gt / else    on a per-pixel value
//   setp_gt, (p0)   predication
//   call / label    a subroutine
//   if b0           a static branch on the application's boolean, Invert
//
// n, 0 to 7, comes from eight bands across x. The pixel checks the loop's
// sum against n (n + 1) / 2 and its count against n; the if/else against
// a cmp; the predicated write against a cmp; the subroutine's add. It
// draws, the first failure in this order winning:
//
//   red      the loop wrong
//   blue     the if/else wrong
//   magenta  the predicate wrong
//   yellow   the call wrong
//   green    all right (brighter for larger n)
//
// Invert true flips every colour to white minus it.

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
bool     Invert = false;    // b0, through the pass's PixelShaderConstantB
DWORD    BCLR   = 0xff202020;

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

technique Flow
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShaderConstantB[0] = <Invert>;
        PixelShader = asm
        {
            ps_3_0
            def c0, 0.5, 7.99, 1, 0
            def c1, 10, -1, 1, 3.5
            def c2, 0.0642857, 100, 0.55, 0
            defi i0, 8, 0, 1, 0
            dcl_texcoord0 v0.xyz

            // n = floor(saturate(x / 2 + 1 / 2) x 7.99)
            mad_sat r0.x, v0.x, c0.x, c0.x
            mul r0.x, r0.x, c0.y
            frc r0.y, r0.x
            add r0.x, r0.x, -r0.y

            // the sum of i + 1 and the count, while i < n
            mov r1.xy, c0.w
            mov r2.x, c0.w
            loop aL, i0
                break_ge r2.x, r0.x
                add r2.x, r2.x, c0.z
                add r1.x, r1.x, r2.x
                add r1.y, r1.y, c0.z
            endloop
            add r3.x, r0.x, c0.z
            mul r3.x, r3.x, r0.x
            mad r3.x, r3.x, -c0.x, r1.x
            add r3.y, r1.y, -r0.x

            // if/else on y against cmp: (y > 0 ? 1 : -1) (n + 10)
            if_gt v0.y, c0.w
                add r4.x, r0.x, c1.x
            else
                add r4.x, -r0.x, -c1.x
            endif
            cmp r4.y, -v0.y, c1.y, c1.z
            add r4.z, r0.x, c1.x
            mad r4.x, r4.y, -r4.z, r4.x

            // predicated write against cmp: n > 3.5
            mov r5.x, c0.w
            setp_gt p0.x, r0.x, c1.w
            (p0.x) mov r5.x, c0.z
            add r5.y, r0.x, -c1.w
            cmp r5.y, r5.y, c0.z, c0.w
            add r5.x, r5.x, -r5.y

            // the subroutine adds 100
            mov r6.x, c0.w
            call l0
            add r6.x, r6.x, -c2.y

            mov r7, c0.wzwz
            mad r7.y, r0.x, c2.x, c2.z
            if_gt r6_abs.x, c0.x
                mov r7, c0.zzwz
            endif
            if_gt r5_abs.x, c0.x
                mov r7, c0.zwzz
            endif
            if_gt r4_abs.x, c0.x
                mov r7, c0.wwzz
            endif
            max r3.x, r3_abs.x, r3_abs.y
            if_gt r3.x, c0.x
                mov r7, c0.zwwz
            endif
            if b0
                add r7.xyz, c0.z, -r7
            endif
            mov oC0, r7
            ret

            label l0
            add r6.x, r6.x, c2.y
            ret
        };
    }
}
