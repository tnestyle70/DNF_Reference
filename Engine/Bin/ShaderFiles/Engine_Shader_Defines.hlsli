// 모든 2D 셰이더가 함께 쓰는 샘플러와 상태. 이름을 바꾸면 이 파일을 include한 모든 .hlsl을 다시 빌드한다.
// 2D는 정렬로 앞뒤를 정하므로 깊이 상태는 끄는 것 하나만 둔다.

sampler LinearSampler = sampler_state
{
    Filter = MIN_MAG_MIP_LINEAR;
    AddressU = WRAP;
    AddressV = WRAP;
};

// 도트의 윤곽에는 가장 가까운 텍셀 한 개만 사용한다. 확대 시 인접 색과 반투명 픽셀을 섞지 않는다.
// CLAMP는 시트 전체의 바깥 경계를 막는다. 시트 내부의 다른 자세는 각 프레임의 UV 사각형으로 구분한다.
sampler PointSampler = sampler_state
{
    Filter = MIN_MAG_MIP_POINT;
    AddressU = CLAMP;
    AddressV = CLAMP;
};

// 시계 방향이 앞면이다. CVIBufferRect의 정점 순서가 시계 방향이라 음수 배율로 뒤집으면 뒷면이 되어 그려지지 않는다.
// 좌우 반전은 g_vUVRect의 폭을 음수로 넣는다(Shader_VtxTex.hlsl).
RasterizerState RS_Default
{
    FillMode = Solid;
    CullMode = Back;
    FrontCounterClockwise = false;
};

DepthStencilState DSS_ZNone
{
    DepthEnable = false;
    DepthWriteMask = zero;
};

BlendState BS_Default
{
    BlendEnable[0] = false;
};

BlendState BS_AlphaBlend
{
    BlendEnable[0] = true;
    SrcBlend = Src_Alpha;
    DestBlend = Inv_Src_Alpha;
    BlendOp = Add;
};

BlendState BS_Additive
{
    BlendEnable[0] = true;
    SrcBlend = One;
    DestBlend = One;
    BlendOp = Add;
};
