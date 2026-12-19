// screenEffect.fxo의 ps_3_0 명령과 상수에서 확인한 연산을 DX11로 옮긴다.
// xy는 효과 영역의 실제 픽셀 크기, z는 SCREEN_EFFECT, w는 한 주기 안의 시각이다.
float4 g_vScreenEffect;

VS_OUT VS_SCREEN(VS_IN In)
{
    VS_OUT Out;
    // 렌더 대상의 일부만 다시 그릴 수 있도록 카메라 대신 지정한 뷰포트에 사각형을 채운다.
    Out.vPosition = float4(In.vPosition.xy * 2.f, 0.f, 1.f);
    Out.vTexcoord = In.vTexcoord;
    return Out;
}

float4 Read_Screen(float2 pixel)
{
    // 미리보기 바깥의 편집 도구나 레터박스가 가장자리 표본에 섞이지 않게 한다.
    int2 index = int2(clamp(floor(pixel), 0.f, g_vScreenEffect.xy - 1.f));
    return g_Texture.Load(int3(index, 0));
}

float4 PS_SCREEN(PS_IN In) : SV_TARGET0
{
    float2 size = g_vScreenEffect.xy;
    float2 pixel = In.vTexcoord * size;
    float4 scene = Read_Screen(pixel);
    int mode = int(g_vScreenEffect.z);

    if (mode == 1) // pass_gray
    {
        float gray = dot(scene.rgb, float3(.30f, .59f, .11f));
        return float4(gray.xxx, scene.a);
    }
    if (mode == 2) // pass_sepia
    {
        return float4(dot(scene.rgb, float3(.393f, .769f, .189f)),
                      dot(scene.rgb, float3(.349f, .686f, .168f)),
                      dot(scene.rgb, float3(.272f, .534f, .131f)), scene.a);
    }
    if (mode == 3) // pass_retro
    {
        // effect_Size는 시연용 5픽셀이다. 원본처럼 소수부를 버린 블록의 첫 표본을 쓴다.
        return Read_Screen(floor(pixel / 5.f) * 5.f);
    }
    if (mode == 4) // pass_blur
    {
        // 원본 VS의 x = 3, 1 표본에 PS가 x - 4를 추가한다. 결과는 4×4 균등 평균이다.
        float4 sum = 0.f;
        [unroll] for (int x = -3; x <= 3; x += 2)
        {
            [unroll] for (int y = -3; y <= 3; y += 2)
            {
                sum += Read_Screen(pixel + float2(x, y));
            }
        }
        return sum * .0625f;
    }
    if (mode == 5) // pass_wave
    {
        // 원본은 세로 UV에 텍스처의 가로 길이를 곱한다. 시연에서는 진폭 5픽셀, 주기 1초로 둔다.
        float phase = In.vTexcoord.y * size.x / 360.f + g_vScreenEffect.w;
        return Read_Screen(pixel + float2(5.f * sin(phase * 6.28318548f), 0.f));
    }

    // 두 번째 텍스처와 게임의 실행 인자가 없는 화면 검사용 프리셋이다.
    // 캡처한 월드만 읽고 재생 시점에 UI로 넘어갈 알파는 유지한다.
    if (mode == 7) // pass_dark
    {
        float3 dim = (.4f * scene.rgb + dot(scene.rgb, float3(.15f, .15f, .15f))) * .85f;
        float2 delta = In.vTexcoord - .5f;
        delta.x *= size.x / size.y;
        float mask = 1.f - smoothstep(.14f, .52f, length(delta));
        return float4(lerp(dim, scene.rgb * float3(1.03f, 1.03f, 1.f), mask), scene.a);
    }
    if (mode == 8) // pass_glitch
    {
        float band = floor(pixel.y / 9.f) + floor(g_vScreenEffect.w * 12.f);
        float2 dx = float2(2.f + 3.f * frac(band * .618034f), 0.f);
        return float4(Read_Screen(pixel + dx).r, scene.g, Read_Screen(pixel - dx).b, scene.a);
    }
    if (mode == 9) // pass_dissolve
    {
        // 같은 장면 위에서 clip하면 차이가 보이지 않으므로 지운 픽셀에 암전 배경을 넣는다.
        float threshold = .35f - .17f * cos(g_vScreenEffect.w * 6.28318548f);
        float edge = scene.r - threshold;
        float3 color = edge < 0.f ? float3(.03f, .02f, .05f) :
                       edge < .03f ? float3(1.f, .72f, .28f) : scene.rgb;
        return float4(color, scene.a);
    }
    if (mode == 10) // pass_scene_transition
    {
        float height = .05f * sin(In.vTexcoord.y * 19.f);
        float threshold = .5f - .38f * cos(g_vScreenEffect.w * 6.28318548f);
        float reveal = smoothstep(-.04f, .04f, In.vTexcoord.x + height - threshold);
        return float4(lerp(scene.bgr * .45f, scene.rgb, reveal), scene.a);
    }
    if (mode == 11) // pass_hsbc
    {
        float3 hue = float3(.977f, .16f, -.137f);
        float3 c = float3(dot(hue, scene.rgb), dot(hue.zxy, scene.rgb), dot(hue.yzx, scene.rgb));
        c = lerp(dot(c, float3(.30f, .59f, .11f)).xxx, c, 1.12f);
        float3 contrast = lerp(2.f * c * saturate(c), 1.f - 2.f * (1.f - c) * (1.f - saturate(c)),
                               step(.5f, c));
        return float4(pow(saturate(lerp(c, contrast, .22f)), .96f) + .01f, scene.a);
    }
    if (mode == 12) // pass_colorBlindness. LMS 변환 사이의 치환 계수는 시연용이다.
    {
        float3 lms = float3(dot(scene.rgb, float3(17.8824f, 43.5161f, 4.1194f)),
                            dot(scene.rgb, float3(3.4557f, 27.1554f, 3.8671f)),
                            dot(scene.rgb, float3(.029999f, .1843f, 1.4671f)));
        lms.x = 2.02344f * lms.y - 2.52581f * lms.z;
        float3 reduced = float3(dot(lms, float3(.0809446f, -.130504f, .116714f)),
                                dot(lms, float3(-.0102483f, .054019f, -.113612f)),
                                dot(lms, float3(-.000367778f, -.00411735f, .693502f)));
        float3 error = scene.rgb - reduced;
        return float4(scene.r, scene.gb + .7f * error.r + .9f * error.gb, scene.a);
    }

    // pass_radialblur. 원본의 중심 방향 누적과 ratio 보간을 사용한다.
    // 중심·표본 수·간격·원본 혼합률은 실행 인자를 확인할 수 없어 시연값을 사용한다.
    float3 sum = scene.rgb;
    [unroll] for (int i = 1; i < 12; ++i)
    {
        sum += Read_Screen(lerp(pixel, size * .5f, i * 4.f / size.x)).rgb;
    }
    return float4(lerp(sum / 12.f, scene.rgb, .15f), 1.f);
}
