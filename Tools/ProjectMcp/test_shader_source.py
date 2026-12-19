"""내장한 소스 예제로 분석기를 확인한다. 셰이더 컴파일러는 필요 없다."""
import json
import unittest

from shader_source import MAX_RESULT_BYTES, MAX_SOURCE_BYTES, inspect_source


class ShaderSourceTests(unittest.TestCase):
    def test_pass_filter_and_profiles(self):
        text = '''#include "Common.hlsli"
float4 VS_INNER(float4 v:POSITION) : SV_Position { return v; }
float4 Tint() : SV_Target { return g_Color; }
float4 Copy() : SV_Target { return 1; }
technique11 Main {
    pass Opaque { VertexShader = compile vs_5_0 VS_INNER(); PixelShader = compile ps_5_0 Copy(); }
    pass Blend {
        SetVertexShader(CompileShader(vs_5_0, VS_INNER()));
        SetPixelShader(CompileShader(ps_5_0, Tint()));
    }
}
technique10 Other { pass Opaque { PixelShader = compile ps_4_0 Copy(); } }
'''
        all_passes = inspect_source(text)
        self.assertEqual([p['name'] for p in all_passes['passes']], ['Opaque', 'Blend', 'Opaque'])
        self.assertEqual(all_passes['passes'][0]['stages'][1]['profile'], 'ps_5_0')
        self.assertEqual(len(inspect_source(text, 'Opaque')['techniques']), 2)
        result = inspect_source(text, 'Blend')
        self.assertEqual(result['techniques'], [{'name': 'Main', 'line': 5}])
        self.assertEqual([e['name'] for e in result['entries']], ['VS_INNER', 'Tint'])
        self.assertEqual(result['passes'][0]['stages'][1],
                         {'stage': 'ps', 'entry': 'Tint', 'profile': 'ps_5_0', 'line': 9})
        self.assertEqual(result['entries'][1]['returns'], [{'line': 3, 'expression': 'g_Color'}])
        self.assertFalse(inspect_source(text, 'blend')['entries'])
        self.assertFalse(inspect_source(text, 'unknown')['passes'])

    def test_compute_globals_and_local_writes(self):
        text = '''static const float PI = 3.14159265f;
cbuffer Camera : register(b0) {
    row_major matrix View, Proj;
    float2 Screen;
};
Texture2D<float> Depth : register(t0);
SamplerState Point : register(s1);
RWTexture2D<float> Result : register(u0, space1);
[numthreads(8,8,1)]
void DispatchMain(uint3 id: SV_DispatchThreadID)
{
    if (id.x > Screen.x) return;
    float local = Depth[id.xy];
    if (Result[id.xy] == 0) return;
    Result[id.xy] = local;
}
'''
        result = inspect_source(text)
        self.assertEqual(result['buffers'][0]['register'], 'b0')
        self.assertEqual([r['register'] for r in result['resources']], ['t0', 's1', 'u0, space1'])
        self.assertEqual([c['name'] for c in result['constants']], ['PI', 'View', 'Proj', 'Screen'])
        self.assertEqual(result['constants'][0]['default'], '3.14159265f')
        self.assertEqual(result['constants'][2]['buffer'], 'Camera')
        entry = result['entries'][0]
        self.assertEqual((entry['stage'], entry['numthreads'], entry['line']), ('cs', [8, 8, 1], 10))
        self.assertEqual([r['line'] for r in entry['returns']], [12, 14])
        self.assertEqual(entry['writes'], [{'line': 15, 'expression': 'Result[id.xy] = local'}])

    def test_unexpanded_include_and_ignored_literals(self):
        text = r'''// #include "no.fx"
/* technique11 Fake { pass Dummy { } }
#include <also_no.hlsl> */
#define RENDER_PASS_LEAF 5 // branch only
#include "Shader_Deferred.hlsl"
#include <fake/../library.hlsli>
#define SAMPLE "pass Evil {}"
const char* label = "escaped \" quote // #include <hidden> ";
'''
        result = inspect_source(text.replace('\n', '\r\n'))
        self.assertEqual(result['includes'], [{'name': 'Shader_Deferred.hlsl', 'line': 5},
                                              {'name': 'fake/../library.hlsli', 'line': 6}])
        self.assertEqual(result['defines'], [{'name': 'RENDER_PASS_LEAF', 'line': 4, 'value': '5'}])
        self.assertFalse(result['passes'])
        self.assertFalse(result['entries'])

    def test_declaration_defaults_and_explicit_entries(self):
        text = '''struct Inputs { float4 pos : POSITION; float2 uv : TEXCOORD0; };
float4 color = float4(.1, .2, 1, 1);
float weights[2] = {0.2, 0.8};
#pragma vertex Setup
float4 Setup(Inputs i) : SV_Position { return i.pos; }
[shader("pixel")] float4 Shade() : SV_Target { /* return bad; */ return color; }
void CS_Main() { return; }
'''
        result = inspect_source(text)
        self.assertEqual([row['stage'] for row in result['entries']], ['vs', 'ps', 'cs'])
        self.assertEqual(result['structs'][0]['fields'][1]['declaration'], 'float2 uv : TEXCOORD0')
        self.assertEqual(result['constants'][0]['default'], 'float4(.1, .2, 1, 1)')
        self.assertEqual(result['constants'][1]['default'], '{0.2, 0.8}')
        self.assertEqual(result['constants'][1]['array'], '[2]')

    def test_limits_and_malformed_input(self):
        with self.assertRaises(ValueError):
            inspect_source('가' * (MAX_SOURCE_BYTES // 3 + 1))
        with self.assertRaises(ValueError):
            inspect_source('', 'a' * 129)
        self.assertEqual(inspect_source('/*' + 'x' * (MAX_SOURCE_BYTES - 2))['entries'], [])
        result = inspect_source('float value = {1};\n' * 12000)
        self.assertTrue(result['truncated'])
        self.assertLessEqual(len(json.dumps(result).encode()), MAX_RESULT_BYTES)
        self.assertEqual(inspect_source('float a = ' + '{}' * 24000 + ';')['passes'], [])


if __name__ == '__main__':
    unittest.main()

