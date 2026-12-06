// Shader Model 3.0 constant registers, for EffectEdit (DirectX SDK
// Summer 2004). README.md here.
//
// ps_3_0 has 224 float constants, c0-c223 (ps_3_0 registers page), and
// no relative addressing of them: only the input registers take aL (the
// assembler refuses c#[aL] in every form). Table is bound to c0-c223, so
// the effect sets all 224 as application constants (SETPIXELSHADERCONST
// at the DDI), and the shader reads each of c0-c219 by a literal index:
//
//   Table[i] = (i, 0, 0, 1) for i 0 to 219
//   c220 = (0, 1, 24090, 0.5), c221 = (219, 0, 0, 1), c222 = (10^6, 0,
//   0, 0), c223 = (0.001, 0, 0, 1), the tolerance
//
// The literals live in the table because ps_3_0's defs take constant
// registers too, and there are none left. Each read is multiplied by
// one, the vertex's w (1), which the compiler cannot know: otherwise the
// whole sum depends on constants alone and the effect compiler moves it
// to a CPU preshader, out of the pixel shader. (An assembly pixel shader
// would fix the instructions, but an effect sets its constants only
// through the pass's PixelShaderConstantF, one register a state.)
//
// The x's of c0-c219 must sum to 219 x 220 / 2 = 24090, and c219 must be
// c221.
//
//   green    both right
//   red      the sum wrong
//   blue     the sum right, c219 wrong
//
// compile-sm3-effects.ps1's listing must show c0-c223 read and no def.

float4x4 WorldViewProj : WORLDVIEWPROJECTION;
DWORD    BCLR          = 0xff202020;

float4 Table[224] : register(c0) =
{
    0,0,0,1, 1,0,0,1, 2,0,0,1, 3,0,0,1, 4,0,0,1, 5,0,0,1, 6,0,0,1, 7,0,0,1,
    8,0,0,1, 9,0,0,1, 10,0,0,1, 11,0,0,1, 12,0,0,1, 13,0,0,1, 14,0,0,1, 15,0,0,1,
    16,0,0,1, 17,0,0,1, 18,0,0,1, 19,0,0,1, 20,0,0,1, 21,0,0,1, 22,0,0,1, 23,0,0,1,
    24,0,0,1, 25,0,0,1, 26,0,0,1, 27,0,0,1, 28,0,0,1, 29,0,0,1, 30,0,0,1, 31,0,0,1,
    32,0,0,1, 33,0,0,1, 34,0,0,1, 35,0,0,1, 36,0,0,1, 37,0,0,1, 38,0,0,1, 39,0,0,1,
    40,0,0,1, 41,0,0,1, 42,0,0,1, 43,0,0,1, 44,0,0,1, 45,0,0,1, 46,0,0,1, 47,0,0,1,
    48,0,0,1, 49,0,0,1, 50,0,0,1, 51,0,0,1, 52,0,0,1, 53,0,0,1, 54,0,0,1, 55,0,0,1,
    56,0,0,1, 57,0,0,1, 58,0,0,1, 59,0,0,1, 60,0,0,1, 61,0,0,1, 62,0,0,1, 63,0,0,1,
    64,0,0,1, 65,0,0,1, 66,0,0,1, 67,0,0,1, 68,0,0,1, 69,0,0,1, 70,0,0,1, 71,0,0,1,
    72,0,0,1, 73,0,0,1, 74,0,0,1, 75,0,0,1, 76,0,0,1, 77,0,0,1, 78,0,0,1, 79,0,0,1,
    80,0,0,1, 81,0,0,1, 82,0,0,1, 83,0,0,1, 84,0,0,1, 85,0,0,1, 86,0,0,1, 87,0,0,1,
    88,0,0,1, 89,0,0,1, 90,0,0,1, 91,0,0,1, 92,0,0,1, 93,0,0,1, 94,0,0,1, 95,0,0,1,
    96,0,0,1, 97,0,0,1, 98,0,0,1, 99,0,0,1, 100,0,0,1, 101,0,0,1, 102,0,0,1, 103,0,0,1,
    104,0,0,1, 105,0,0,1, 106,0,0,1, 107,0,0,1, 108,0,0,1, 109,0,0,1, 110,0,0,1, 111,0,0,1,
    112,0,0,1, 113,0,0,1, 114,0,0,1, 115,0,0,1, 116,0,0,1, 117,0,0,1, 118,0,0,1, 119,0,0,1,
    120,0,0,1, 121,0,0,1, 122,0,0,1, 123,0,0,1, 124,0,0,1, 125,0,0,1, 126,0,0,1, 127,0,0,1,
    128,0,0,1, 129,0,0,1, 130,0,0,1, 131,0,0,1, 132,0,0,1, 133,0,0,1, 134,0,0,1, 135,0,0,1,
    136,0,0,1, 137,0,0,1, 138,0,0,1, 139,0,0,1, 140,0,0,1, 141,0,0,1, 142,0,0,1, 143,0,0,1,
    144,0,0,1, 145,0,0,1, 146,0,0,1, 147,0,0,1, 148,0,0,1, 149,0,0,1, 150,0,0,1, 151,0,0,1,
    152,0,0,1, 153,0,0,1, 154,0,0,1, 155,0,0,1, 156,0,0,1, 157,0,0,1, 158,0,0,1, 159,0,0,1,
    160,0,0,1, 161,0,0,1, 162,0,0,1, 163,0,0,1, 164,0,0,1, 165,0,0,1, 166,0,0,1, 167,0,0,1,
    168,0,0,1, 169,0,0,1, 170,0,0,1, 171,0,0,1, 172,0,0,1, 173,0,0,1, 174,0,0,1, 175,0,0,1,
    176,0,0,1, 177,0,0,1, 178,0,0,1, 179,0,0,1, 180,0,0,1, 181,0,0,1, 182,0,0,1, 183,0,0,1,
    184,0,0,1, 185,0,0,1, 186,0,0,1, 187,0,0,1, 188,0,0,1, 189,0,0,1, 190,0,0,1, 191,0,0,1,
    192,0,0,1, 193,0,0,1, 194,0,0,1, 195,0,0,1, 196,0,0,1, 197,0,0,1, 198,0,0,1, 199,0,0,1,
    200,0,0,1, 201,0,0,1, 202,0,0,1, 203,0,0,1, 204,0,0,1, 205,0,0,1, 206,0,0,1, 207,0,0,1,
    208,0,0,1, 209,0,0,1, 210,0,0,1, 211,0,0,1, 212,0,0,1, 213,0,0,1, 214,0,0,1, 215,0,0,1,
    216,0,0,1, 217,0,0,1, 218,0,0,1, 219,0,0,1,
    0,1,24090,0.5, 219,0,0,1, 1000000,0,0,0, 0.001,0,0,1
};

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
    float sum = Table[0].x * one;
    float4 diff;
    float worst;
    float sum_ok;
    float row_ok;

    sum += Table[1].x * one;
    sum += Table[2].x * one;
    sum += Table[3].x * one;
    sum += Table[4].x * one;
    sum += Table[5].x * one;
    sum += Table[6].x * one;
    sum += Table[7].x * one;
    sum += Table[8].x * one;
    sum += Table[9].x * one;
    sum += Table[10].x * one;
    sum += Table[11].x * one;
    sum += Table[12].x * one;
    sum += Table[13].x * one;
    sum += Table[14].x * one;
    sum += Table[15].x * one;
    sum += Table[16].x * one;
    sum += Table[17].x * one;
    sum += Table[18].x * one;
    sum += Table[19].x * one;
    sum += Table[20].x * one;
    sum += Table[21].x * one;
    sum += Table[22].x * one;
    sum += Table[23].x * one;
    sum += Table[24].x * one;
    sum += Table[25].x * one;
    sum += Table[26].x * one;
    sum += Table[27].x * one;
    sum += Table[28].x * one;
    sum += Table[29].x * one;
    sum += Table[30].x * one;
    sum += Table[31].x * one;
    sum += Table[32].x * one;
    sum += Table[33].x * one;
    sum += Table[34].x * one;
    sum += Table[35].x * one;
    sum += Table[36].x * one;
    sum += Table[37].x * one;
    sum += Table[38].x * one;
    sum += Table[39].x * one;
    sum += Table[40].x * one;
    sum += Table[41].x * one;
    sum += Table[42].x * one;
    sum += Table[43].x * one;
    sum += Table[44].x * one;
    sum += Table[45].x * one;
    sum += Table[46].x * one;
    sum += Table[47].x * one;
    sum += Table[48].x * one;
    sum += Table[49].x * one;
    sum += Table[50].x * one;
    sum += Table[51].x * one;
    sum += Table[52].x * one;
    sum += Table[53].x * one;
    sum += Table[54].x * one;
    sum += Table[55].x * one;
    sum += Table[56].x * one;
    sum += Table[57].x * one;
    sum += Table[58].x * one;
    sum += Table[59].x * one;
    sum += Table[60].x * one;
    sum += Table[61].x * one;
    sum += Table[62].x * one;
    sum += Table[63].x * one;
    sum += Table[64].x * one;
    sum += Table[65].x * one;
    sum += Table[66].x * one;
    sum += Table[67].x * one;
    sum += Table[68].x * one;
    sum += Table[69].x * one;
    sum += Table[70].x * one;
    sum += Table[71].x * one;
    sum += Table[72].x * one;
    sum += Table[73].x * one;
    sum += Table[74].x * one;
    sum += Table[75].x * one;
    sum += Table[76].x * one;
    sum += Table[77].x * one;
    sum += Table[78].x * one;
    sum += Table[79].x * one;
    sum += Table[80].x * one;
    sum += Table[81].x * one;
    sum += Table[82].x * one;
    sum += Table[83].x * one;
    sum += Table[84].x * one;
    sum += Table[85].x * one;
    sum += Table[86].x * one;
    sum += Table[87].x * one;
    sum += Table[88].x * one;
    sum += Table[89].x * one;
    sum += Table[90].x * one;
    sum += Table[91].x * one;
    sum += Table[92].x * one;
    sum += Table[93].x * one;
    sum += Table[94].x * one;
    sum += Table[95].x * one;
    sum += Table[96].x * one;
    sum += Table[97].x * one;
    sum += Table[98].x * one;
    sum += Table[99].x * one;
    sum += Table[100].x * one;
    sum += Table[101].x * one;
    sum += Table[102].x * one;
    sum += Table[103].x * one;
    sum += Table[104].x * one;
    sum += Table[105].x * one;
    sum += Table[106].x * one;
    sum += Table[107].x * one;
    sum += Table[108].x * one;
    sum += Table[109].x * one;
    sum += Table[110].x * one;
    sum += Table[111].x * one;
    sum += Table[112].x * one;
    sum += Table[113].x * one;
    sum += Table[114].x * one;
    sum += Table[115].x * one;
    sum += Table[116].x * one;
    sum += Table[117].x * one;
    sum += Table[118].x * one;
    sum += Table[119].x * one;
    sum += Table[120].x * one;
    sum += Table[121].x * one;
    sum += Table[122].x * one;
    sum += Table[123].x * one;
    sum += Table[124].x * one;
    sum += Table[125].x * one;
    sum += Table[126].x * one;
    sum += Table[127].x * one;
    sum += Table[128].x * one;
    sum += Table[129].x * one;
    sum += Table[130].x * one;
    sum += Table[131].x * one;
    sum += Table[132].x * one;
    sum += Table[133].x * one;
    sum += Table[134].x * one;
    sum += Table[135].x * one;
    sum += Table[136].x * one;
    sum += Table[137].x * one;
    sum += Table[138].x * one;
    sum += Table[139].x * one;
    sum += Table[140].x * one;
    sum += Table[141].x * one;
    sum += Table[142].x * one;
    sum += Table[143].x * one;
    sum += Table[144].x * one;
    sum += Table[145].x * one;
    sum += Table[146].x * one;
    sum += Table[147].x * one;
    sum += Table[148].x * one;
    sum += Table[149].x * one;
    sum += Table[150].x * one;
    sum += Table[151].x * one;
    sum += Table[152].x * one;
    sum += Table[153].x * one;
    sum += Table[154].x * one;
    sum += Table[155].x * one;
    sum += Table[156].x * one;
    sum += Table[157].x * one;
    sum += Table[158].x * one;
    sum += Table[159].x * one;
    sum += Table[160].x * one;
    sum += Table[161].x * one;
    sum += Table[162].x * one;
    sum += Table[163].x * one;
    sum += Table[164].x * one;
    sum += Table[165].x * one;
    sum += Table[166].x * one;
    sum += Table[167].x * one;
    sum += Table[168].x * one;
    sum += Table[169].x * one;
    sum += Table[170].x * one;
    sum += Table[171].x * one;
    sum += Table[172].x * one;
    sum += Table[173].x * one;
    sum += Table[174].x * one;
    sum += Table[175].x * one;
    sum += Table[176].x * one;
    sum += Table[177].x * one;
    sum += Table[178].x * one;
    sum += Table[179].x * one;
    sum += Table[180].x * one;
    sum += Table[181].x * one;
    sum += Table[182].x * one;
    sum += Table[183].x * one;
    sum += Table[184].x * one;
    sum += Table[185].x * one;
    sum += Table[186].x * one;
    sum += Table[187].x * one;
    sum += Table[188].x * one;
    sum += Table[189].x * one;
    sum += Table[190].x * one;
    sum += Table[191].x * one;
    sum += Table[192].x * one;
    sum += Table[193].x * one;
    sum += Table[194].x * one;
    sum += Table[195].x * one;
    sum += Table[196].x * one;
    sum += Table[197].x * one;
    sum += Table[198].x * one;
    sum += Table[199].x * one;
    sum += Table[200].x * one;
    sum += Table[201].x * one;
    sum += Table[202].x * one;
    sum += Table[203].x * one;
    sum += Table[204].x * one;
    sum += Table[205].x * one;
    sum += Table[206].x * one;
    sum += Table[207].x * one;
    sum += Table[208].x * one;
    sum += Table[209].x * one;
    sum += Table[210].x * one;
    sum += Table[211].x * one;
    sum += Table[212].x * one;
    sum += Table[213].x * one;
    sum += Table[214].x * one;
    sum += Table[215].x * one;
    sum += Table[216].x * one;
    sum += Table[217].x * one;
    sum += Table[218].x * one;
    sum += Table[219].x * one;

    // c219 against c221 by its largest difference. No branch and no
    // literal: each test becomes a 0/1 flag by saturate, the colours are
    // mixed by it, and every number (colours, limits, the flag's scale in
    // c222) comes from the table. The Summer 2004 compiler, with all 224
    // registers bound, crashed EffectEdit on an if here (no register for
    // its literal, measured on the host).
    diff = abs(Table[219] * one - Table[221]);
    worst = max(max(diff.x, diff.y), max(diff.z, diff.w));
    sum_ok = saturate((Table[220].w - abs(sum - Table[220].z)) *
                      Table[222].x);
    row_ok = saturate((Table[223].x - worst) * Table[222].x);
    return float4(Table[220].y - sum_ok, sum_ok * row_ok,
                  sum_ok * (Table[220].y - row_ok), one);
}

technique Constants
{
    pass P0
    {
        VertexShader = compile vs_3_0 VS();
        PixelShader  = compile ps_3_0 PS();
    }
}
