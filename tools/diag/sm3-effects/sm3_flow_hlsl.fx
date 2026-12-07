// Shader Model 3.0 flow control in HLSL, for V9XD9's Sm3Flow row and
// EffectEdit (DirectX SDK Summer 2004). docs\plans\directx9c-shader-
// model-3.md's PS 3.0 step, slice 5b; README.md here.
//
// sm3_flow.fx is the same check in assembly. This one is HLSL with
// [loop] and [branch], so fxc keeps the flow control dynamic, and reads
// its loop count and a boolean from the application, so the driver's
// integer and boolean constants (SETPIXELSHADERCONSTI/B) are on the path:
//
//   Count, i0   the loop's count: the application sets 8
//   Flip, b0    a static branch: the application sets true
//
// n, 0 to 7, comes from eight bands across x. The pixel checks the
// loop's sum against n (n + 1) / 2 and its count against n, the if/else
// on y against sign(y) (n + 10), and that Flip read true. It draws, the
// first failure in this order winning:
//
//   red      the loop wrong
//   blue     the if/else wrong
//   yellow   Flip read false
//   green    all right

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
int      Count = 8;
bool     Flip = true;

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
    float n = floor(saturate(obj.x * 0.5 + 0.5) * 7.99);
    float sum = 0;
    float steps = 0;
    float i = 0;
    float side;
    float flip = 0;
    int k;

    [loop] for (k = 0; k < Count; k++) {
        [branch] if (i >= n) {
            break;
        }
        i += 1;
        sum += i;
        steps += 1;
    }
    [branch] if (obj.y > 0) {
        side = n + 10;
    } else {
        side = -n - 10;
    }
    /* A loop inside, so fxc cannot flatten the branch into a cmp on a
     * float constant and must read Flip from b0. */
    [branch] if (Flip) {
        [loop] for (k = 0; k < Count; k++) {
            flip += 1;
        }
    }

    if (abs(sum - n * (n + 1) * 0.5) > 0.5 || abs(steps - n) > 0.5) {
        return float4(1, 0, 0, 1);
    }
    if (abs(side - sign(obj.y) * (n + 10)) > 0.5) {
        return float4(0, 0, 1, 1);
    }
    if (abs(flip - 8) > 0.5) {
        return float4(1, 1, 0, 1);
    }
    return float4(0, 1, 0, 1);
}

technique FlowHlsl
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader = compile ps_3_0 PS();
    }
}
