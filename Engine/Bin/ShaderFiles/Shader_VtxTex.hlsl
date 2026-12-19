#include "Engine_Shader_Defines.hlsli"

// CUIObject와 2D 세계 객체가 함께 쓴다. 정점은 -0.5~0.5 사각형이고 월드 행렬이 크기와 위치를 정한다.
matrix g_WorldMatrix, g_ViewMatrix, g_ProjMatrix;
texture2D g_Texture;

// 단위 사각형의 UV를 시트 한 칸으로 옮긴다. xy는 시작 UV, zw는 끝까지 이동할 양이다.
// 좌우 반전은 오른쪽 경계에서 음의 폭으로 읽는다. 다음 그림도 자신의 영역을 매번 바인딩한다.
float4 g_vUVRect = float4(0.f, 0.f, 1.f, 1.f);

// 그림에 곱할 색. COLOR pass는 그림 없이 이 색만 칠한다.
float4 g_vColor = float4(1.f, 1.f, 1.f, 1.f);

struct VS_IN
{
    float3 vPosition : POSITION;
    float2 vTexcoord : TEXCOORD0;
};

struct VS_OUT
{
    float4 vPosition : SV_POSITION;
    float2 vTexcoord : TEXCOORD0;
};

VS_OUT VS_MAIN(VS_IN In)
{
    VS_OUT Out = (VS_OUT) 0;

    matrix matWV = mul(g_WorldMatrix, g_ViewMatrix);
    matrix matWVP = mul(matWV, g_ProjMatrix);

    Out.vPosition = mul(float4(In.vPosition, 1.f), matWVP);
    Out.vTexcoord = g_vUVRect.xy + In.vTexcoord * g_vUVRect.zw;

    return Out;
}

struct PS_IN
{
    float4 vPosition : SV_POSITION;
    float2 vTexcoord : TEXCOORD0;
};

struct PS_OUT
{
    float4 vColor : SV_TARGET0;
};

PS_OUT PS_MAIN(PS_IN In)
{
    PS_OUT Out = (PS_OUT) 0;

    Out.vColor = g_Texture.Sample(LinearSampler, In.vTexcoord) * g_vColor;

    return Out;
}

PS_OUT PS_COLOR(PS_IN In)
{
    PS_OUT Out = (PS_OUT) 0;

    Out.vColor = g_vColor;

    return Out;
}

float4 g_vShape;

PS_OUT PS_POINT(PS_IN input)
{
    PS_OUT output;
    output.vColor = g_Texture.Sample(PointSampler, input.vTexcoord) * g_vColor;
    return output;
}

PS_OUT PS_ELLIPSE(PS_IN input)
{
    float2 radius = g_vShape.xy * .5f;
    float2 fromCenter = (input.vTexcoord * 2.f - 1.f) * radius;
    clip(1.f - dot(fromCenter / radius, fromCenter / radius));
    if (g_vShape.z > 0.f && all(radius > g_vShape.z))
    {
        float2 inside = fromCenter / (radius - g_vShape.z);
        clip(dot(inside, inside) - 1.f);
    }
    PS_OUT output;
    output.vColor = g_vColor;
    return output;
}

// 단일 그림에만 사용한다. 아틀라스의 다른 칸을 읽지 않도록 입력은 독립 텍스처다.
float4 PS_DESATURATE(PS_IN input) : SV_TARGET
{
    float4 src = g_Texture.Sample(PointSampler, input.vTexcoord);
    float luma = dot(src.rgb, float3(.299f, .587f, .114f));
    return float4(lerp(luma.xxx, src.rgb, .32f), src.a) * g_vColor;
}

float4 PS_BLOOM(PS_IN input) : SV_TARGET
{
    uint width, height;
    g_Texture.GetDimensions(width, height);
    float4 src = g_Texture.Sample(PointSampler, input.vTexcoord);
    float3 glow = 0.f;
    // 원본은 24개 변위와 가중치를 외부에서 받는다. 선택 아이콘은 5×5 안에서 거리를 기준으로 둔다.
    [unroll] for (int y = -2; y <= 2; ++y)
    {
        [unroll] for (int x = -2; x <= 2; ++x)
        {
            if (x != 0 || y != 0)
            {
                float2 uv = input.vTexcoord + float2(x, y) / float2(width, height);
                float4 tap = g_Texture.SampleLevel(PointSampler, saturate(uv), 0);
                glow += tap.rgb * tap.a * (.6f - .1f * (abs(x) + abs(y)));
            }
        }
    }
    return float4(src.rgb + .042f * glow, src.a) * g_vColor;
}

// 42픽셀 장비를 확대할 때만 쓴다. 전체 시트의 clamp 대신 현재 칸의 마지막 텍셀에서 이웃을 멈춘다.
float4 ReadIconPixel(int2 pixel, int2 first, int2 last)
{
    return g_Texture.Load(int3(clamp(pixel, first, last), 0));
}

float IconDifference(float4 a, float4 b)
{
    // 제공된 xBR 계열의 휘도 계수다. 투명 텍셀에 남은 RGB는 윤곽을 결정하지 않는다.
    float3 delta = abs(a.rgb * a.a - b.rgb * b.a);
    return dot(delta, float3(14.352f, 28.176f, 5.472f)) + 48.f * abs(a.a - b.a);
}

float4 PS_ICON_EDGE(PS_IN input) : SV_TARGET
{
    uint width, height;
    g_Texture.GetDimensions(width, height);
    float2 size = float2(width, height);
    float2 beginUV = g_vUVRect.xy, endUV = beginUV + g_vUVRect.zw;
    int2 first = int2(round(min(beginUV, endUV) * size));
    int2 last = max(first, int2(round(max(beginUV, endUV) * size)) - 1);
    float2 texel = input.vTexcoord * size;
    int2 p = clamp(int2(floor(texel)), first, last);
    float2 local = frac(texel) - .5f;
    int2 dx = int2(local.x < 0.f ? -1 : 1, 0);
    int2 dy = int2(0, local.y < 0.f ? -1 : 1);

    // 현재 사분면에서 만나는 두 이웃이 같은 윤곽이고 반대쪽은 중심색일 때만 모서리를 깎는다.
    float4 c = ReadIconPixel(p, first, last);
    float4 h = ReadIconPixel(p + dx, first, last), v = ReadIconPixel(p + dy, first, last);
    float4 backH = ReadIconPixel(p - dx, first, last), backV = ReadIconPixel(p - dy, first, last);
    float4 corner = ReadIconPixel(p + dx + dy, first, last);
    float4 opposite = ReadIconPixel(p - dx - dy, first, last);
    float4 sideH = ReadIconPixel(p + dx - dy, first, last), sideV = ReadIconPixel(p - dx + dy, first, last);
    float contrast = min(IconDifference(c, h), IconDifference(c, v));
    float along = 4.f * IconDifference(h, v) + IconDifference(h, corner) + IconDifference(v, corner)
                + IconDifference(sideH, backV) + IconDifference(sideV, backH);
    float across = 4.f * contrast + IconDifference(c, opposite);
    float support = IconDifference(c, backH) + IconDifference(c, backV);
    if (contrast < 3.f || along >= across || support >= contrast)
    {
        return c * g_vColor;
    }

    // 알파가 다른 두 색은 먼저 RGB에 알파를 곱해 보간한 뒤 기존 SrcAlpha 합성용으로 되돌린다.
    float weight = saturate(2.f * (abs(local.x) + abs(local.y) - .5f));
    float4 edge = .5f * (float4(h.rgb * h.a, h.a) + float4(v.rgb * v.a, v.a));
    float4 color = lerp(float4(c.rgb * c.a, c.a), edge, weight);
    return float4(color.rgb / max(color.a, 1.e-6f), color.a) * g_vColor;
}

// 스프라이트 필터는 반전된 칸도 같은 텍셀 경계를 지킨다. 이웃 칸이나 투명 여백의 RGB가 섞이지 않게 한다.
float4 Read_Clip(float2 uv, float2 offset)
{
    uint width, height;
    g_Texture.GetDimensions(width, height);
    float2 size = float2(width, height);
    float2 a = g_vUVRect.xy * size;
    float2 b = (g_vUVRect.xy + g_vUVRect.zw) * size;
    int2 start = int2(round(min(a, b)));
    int2 end = max(start, int2(round(max(a, b))) - 1);
    int2 pixel = int2(floor(uv * size + offset));
    return g_Texture.Load(int3(clamp(pixel, start, end), 0));
}

float4 PS_TRAIL(PS_IN input) : SV_TARGET
{
    // spriteEffect 36396. 7탭 가중합 전에 알파를 곱하고, 일반 알파 합성을 위해 끝에서 돌린다.
    const float weights[7] = {1.f, 6.f, 15.f, 20.f, 15.f, 6.f, 1.f};
    float4 sum = 0.f;
    [unroll] for (int x = -3; x <= 3; ++x)
    {
        float4 tap = Read_Clip(input.vTexcoord, float2(x, 0));
        sum += float4(tap.rgb * tap.a, tap.a) * weights[x + 3];
    }
    return float4(sum.rgb / max(sum.a, .0001f), sum.a / 64.f) * g_vColor;
}

float4 PS_GHOST(PS_IN input) : SV_TARGET
{
    // spriteEffect2의 보조 텍스처는 이 시트에 없다. 잔상에 국한해 프레임 좌표로 대체 마스크를 만든다.
    float2 local = (input.vTexcoord - g_vUVRect.xy) / g_vUVRect.zw;
    float2 cell = floor(local * float2(86, 54));
    float mask = frac(52.982f * frac(dot(cell, float2(.06711f, .00584f))));
    float edge = mask - (.46f - .68f * g_vColor.a);
    clip(edge);
    float4 src = Read_Clip(input.vTexcoord, 0.f);
    src.rgb += float3(.18f, .24f, .40f) * (1.f - smoothstep(0.f, .06f, edge));
    return src * g_vColor;
}

// 체험 입장 초상. 원본 시트 바깥은 기둥의 빛만 남기고 화면 양쪽으로 투명해진다.
// UV 폭이 음수인 전직도 좌우 대칭으로 페이드한다. 조명은 한 번만 알파 합성한다.
float4 PS_TRIAL_PORTRAIT(PS_IN input) : SV_TARGET
{
    float2 uv = input.vTexcoord;
    float2 local = (uv - g_vUVRect.xy) / g_vUVRect.zw;
    float edge = abs(local.x * 2.f - 1.f);
    float4 src = g_Texture.Sample(LinearSampler, saturate(uv));
    src.a *= step(0.f, uv.y) * step(uv.y, 1.f);
    float veil = 1.f - smoothstep(.58f, 1.f, edge);
    float beam = 1.f - smoothstep(.0f, .045f, abs(edge - .36f));
    float halo = 1.f - smoothstep(.0f, .19f, abs(edge - .36f));
    float3 light = float3(.68f, .97f, .94f);
    float3 behind = lerp(light * .35f, light, 1.f - smoothstep(.48f, .96f, edge));
    float3 rgb = lerp(behind, src.rgb, src.a);
    rgb = lerp(rgb, light, .14f * local.y + halo * .19f + beam * .54f);
    return float4(rgb, veil) * g_vColor;
}

float4 PS_CUTIN(PS_IN input) : SV_TARGET
{
    // 시퀀서가 정한 일부 틱에만 RGB를 분리한다. 투명한 배경에는 색을 더하지 않는다.
    float2 uv = input.vTexcoord;
    float4 src = Read_Clip(uv, 0.f);
    return float4(Read_Clip(uv, float2(2, 0)).r, src.g,
                  Read_Clip(uv, float2(-2, 0)).b, src.a) * g_vColor;
}

float4 PS_MIRROR(PS_IN input) : SV_TARGET
{
    // 바깥 테두리는 고정하고, 거울 안에서만 왜곡한다. 페이드가 바뀌면 굴절도 함께 이동한다.
    float2 uv = input.vTexcoord;
    float2 local = (uv - g_vUVRect.xy) / g_vUVRect.zw;
    float weight = saturate(1.f - length((local - .5f) * 2.f));
    float shift = 3.f * sin(local.y * 38.f + g_vColor.a * 6.283185f) * weight;
    return Read_Clip(uv, float2(shift, 0)) * g_vColor;
}

#include "Shader_ScreenEffect.hlsli"

// pass 순서는 Engine_Enums.h의 VTXTEX_PASS와 같다.
// 선형 보간 전에 RGB에 알파를 곱한 시연 전용 시트다. 반전된 UV도 같은 셀 안에서만 읽는다.
BlendState BS_ReplayAlpha
{
    BlendEnable[0] = true;
    SrcBlend = One;
    DestBlend = Inv_Src_Alpha;
    BlendOp = Add;
};

float4 PS_REPLAY(PS_IN input) : SV_TARGET
{
    uint width, height;
    g_Texture.GetDimensions(width, height);
    float2 halfPixel = 0.5f / float2(width, height);
    float2 a = g_vUVRect.xy;
    float2 b = a + g_vUVRect.zw;
    float2 lo = min(a, b) + halfPixel;
    float2 hi = max(lo, max(a, b) - halfPixel);
    float4 pixel = g_Texture.SampleLevel(LinearSampler, clamp(input.vTexcoord, lo, hi), 0);
    return pixel * float4(g_vColor.rgb, 1.f) * g_vColor.a;
}

technique11 DefaultTechnique
{
    pass Default
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_Default, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_MAIN();
    }

    pass AlphaBlend
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_MAIN();
    }

    pass Additive
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_Additive, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_MAIN();
    }

    pass Color
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_COLOR();
    }
    pass PointSprite
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_POINT();
    }
    pass Ellipse
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);

        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_ELLIPSE();
    }
    pass ScreenEffect
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_Default, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_SCREEN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_SCREEN();
    }
    pass SpriteDesaturate
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_DESATURATE();
    }
    pass SpriteBloom
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_BLOOM();
    }
    pass SpriteEdgeScale
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_ICON_EDGE();
    }
    pass SpriteTrail
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_TRAIL();
    }
    pass SpriteGhost
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_GHOST();
    }
    pass SpriteCutin
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_CUTIN();
    }
    pass SpriteMirror
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_MIRROR();
    }
    pass ReplayAlpha
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_ReplayAlpha, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_REPLAY();
    }
    pass ReplayLight
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_Additive, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_REPLAY();
    }
    pass TrialPortrait
    {
        SetRasterizerState(RS_Default);
        SetDepthStencilState(DSS_ZNone, 0);
        SetBlendState(BS_AlphaBlend, float4(0.f, 0.f, 0.f, 0.f), 0xffffffff);
        VertexShader = compile vs_5_0 VS_MAIN();
        GeometryShader = NULL;
        PixelShader = compile ps_5_0 PS_TRIAL_PORTRAIT();
    }
}
