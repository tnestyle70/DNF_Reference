// 각 배경의 DDS는 원화에 맞춘 한 개의 밉을 사용한다. 커다란 삼각형 하나로 배경 전체를 덮는다.
struct VertexOutput
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD;
};

VertexOutput VS(uint vertexId : SV_VertexID)
{
	VertexOutput output;
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.position = float4(output.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return output;
}

Texture2D<float4> background : register(t0);

float4 PS(VertexOutput input) : SV_Target
{
	// 150% 확대에서 픽셀 중심이 원본 텍셀 경계와 일치할 수 있다.
	// 보간의 부동소수 오차만 보정해서 정수 좌표가 이전 텍셀로 떨어지는 것을 막는다.
	uint width, height;
	background.GetDimensions(width, height);
	uint2 texel = uint2(input.uv * float2(width, height) + 0.0002f);
	// 원화의 배경은 완전히 불투명하다. BC7 끝점 양자화가 출력 알파에 섞이지 않게 한다.
	return float4(background.Load(int3(min(texel, uint2(width-1, height-1)), 0)).rgb, 1.f);
}
