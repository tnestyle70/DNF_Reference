// xy는 왼쪽 위, zw는 폭과 높이다. CPU가 카메라 변환을 적용한 뒤 제출한다.
cbuffer SpriteParameters : register(b0)
{
	float4 destination;
	uint4 source;
	float2 targetPixels;
	float opacity;
	float mirror;
};

float4 VS(uint vertexId : SV_VertexID) : SV_Position
{
	float2 corner = float2(vertexId & 1, vertexId >> 1);
	float2 screen = destination.xy + corner * destination.zw;
	return float4(screen / targetPixels * float2(2, -2) + float2(-1, 1), 0, 1);
}

Texture2D<float4> atlas : register(t0);
float4 PS(float4 screen : SV_Position) : SV_Target
{
	// 픽셀 중심을 원본 셀의 텍셀로 역투영한다. 마지막 열에서 옆 프레임으로 넘어가지 않는다.
	float2 position = saturate((screen.xy - destination.xy) / destination.zw);
	uint2 local = min(uint2(position * source.zw), source.zw - 1);
	// 왼쪽을 보는 시전은 현재 프레임 안에서 열만 뒤집으므로 옆 셀의 색을 읽지 않는다.
	if (mirror != 0) local.x = source.z - 1 - local.x;
	float4 color = atlas.Load(int3(source.xy + local, 0));
	float alpha = color.a * opacity;
	return float4(color.rgb * alpha, alpha);
}
