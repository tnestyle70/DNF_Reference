"""demo.py에서 실제 응답을 받은 뒤, 같은 내용의 오프라인 열람본을 만든다."""
import json
from html import escape
from pathlib import Path


def show(value):
    return escape(json.dumps(value, ensure_ascii=False, indent=2))


def write_report(output: Path, evidence: dict):
    runs = evidence["examples"]
    sprite = runs["sprite_binary"]["result"]
    sample = sprite["pixelTest"]
    matches = evidence["draftVsRuntime"]
    stage = runs["depth"]["result"]["stages"][0]
    ao = runs["gtao"]["result"]["analysis"]["entries"]
    groups = [item["numthreads"] for item in ao if item.get("numthreads")]
    depth = ", ".join(f'{item["name"]} {item.get("slot", "")}' for item in stage["resources"])
    channels = ""
    if sample["executed"]:
        expected = sample["expectedRgba"]
        actual = sample["actualRgba"]
        status = "일치" if sample["passed"] else "차이 있음"
        for name, want, got in zip("RGBA", expected, actual):
            channels += f"<tr><th>{name}</th><td>{int(want)}</td><td>{int(got)}</td></tr>"
    else:
        status = "실측 생략"
        channels = f'<tr><td colspan="3">{escape(sample.get("reason", ""))}</td></tr>'

    labels = {
        "sprite_source": "Default 패스에서 어떤 함수를 컴파일하나?",
        "sprite_binary": "저장된 셰이더로 그린 한 픽셀은 어떤 색인가?",
        "gtao": "GTAO 계산 셰이더는 스레드를 어떻게 묶나?",
        "depth": "깊이를 읽는 슬롯과 쓰는 슬롯은 어디인가?",
        "ny_weight": "버섯 게임의 ImmediateSwingWeight 설정값은 얼마인가?",
        "draft": "저작 문서의 버전은 얼마인가?",
        "runtime": "게임이 읽는 실행본의 버전은 얼마인가?",
    }
    sections = []
    for key, run in runs.items():
        method = run["result"].get("method")
        tag = {"source": "소스 분석", "compiled": "컴파일 결과"}.get(method, "JSON 조회")
        sections.append(f"""
        <details>
          <summary><small>{escape(run["project"])} · {tag}</small>{escape(labels[key])}</summary>
          <p>서버에 보낸 인수</p>
          <pre>{show({"name": run["tool"], "arguments": {"project": run["project"], **run["request"]}})}</pre>
          <p>저장된 응답</p><pre>{show(run)}</pre>
        </details>""")

    output.write_text(f"""<!DOCTYPE html>
<html lang="ko"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>게임 프로젝트 MCP 실행 기록</title>
<style>
*{{box-sizing:border-box}}body{{margin:0;background:#fff;color:#162334;font:16px/1.7 'Malgun Gothic',sans-serif}}
main{{max-width:880px;margin:auto;padding:44px 24px 80px}}header{{padding-bottom:20px;border-bottom:3px solid #193656}}
h1,h2,p{{margin:0 0 12px}}h1{{font-size:clamp(1.6rem,4vw,2.45rem);letter-spacing:-.045em}}h2{{margin-top:34px;font-size:1.25rem}}
small{{display:block;color:#165d78;font-size:13px;font-weight:700}}section{{display:flex;gap:28px;flex-wrap:wrap;align-items:center}}
section>div{{flex:1;min-width:220px}}table{{border-collapse:collapse;min-width:220px}}td,th{{text-align:right;padding:5px 12px;border-bottom:1px solid #cbd4da}}
th:first-child{{text-align:left}}details{{border-top:1px solid #ccd5dc;padding:14px 0}}summary{{cursor:pointer;font-weight:700}}
summary:hover,summary:focus{{color:#0e5b9b}}summary small{{display:inline-block;min-width:210px}}details p{{margin-top:16px}}
pre{{background:#f4f7fa;padding:16px;overflow-wrap:anywhere;white-space:pre-wrap;font:14px/1.55 Consolas,monospace}}
code{{font:15px Consolas,monospace;color:#155778}}footer{{font-size:13px;color:#476077;margin-top:20px}}
@media print{{main{{padding:0}}summary{{break-inside:avoid}}pre{{background:#fff;border-left:2px solid #c5d2de}}}}
</style></head><body><main>
<header><small>game_projects · MCP {escape(evidence["protocol"])}</small><h1>게임 프로젝트 MCP 실행 기록</h1>
<p>AI가 도구에 전달하는 인수와 서버가 돌려준 값을 함께 봅니다. 아래 기록을 펼치면 호출 시각과 파일 해시도 확인할 수 있습니다.</p></header>
<h2>DNF_Reference · 기본 패스 한 픽셀 검사</h2>
<section><div><p><strong>WARP 검사 결과　{status}</strong></p>
<p>저장한 FX11의 <code>DefaultTechnique / Default</code>에서 읽은 값입니다. 한 픽셀의 결과만 확인하고 다른 패스와 실제 게임 화면은 따로 구분합니다.</p>
<small>{escape(runs["sprite_binary"]["created"])} UTC</small></div>
<table><thead><tr><th>채널</th><th>기대값</th><th>실측값</th></tr></thead><tbody>{channels}</tbody></table></section>
<h2>네 프로젝트에서 확인한 값</h2>
<ul><li>WintersEngine · GTAO 소스의 스레드 그룹은 <code>{show(groups[0]) if groups else "확인 불가"}</code>입니다.</li>
<li>LostArk · 컴파일된 Hi-Z 셰이더의 리소스는 <code>{escape(depth)}</code>입니다.</li>
<li>NYPC · 분석 설정의 <code>ImmediateSwingWeight</code>는 {show(runs["ny_weight"]["result"]["value"])}입니다.</li>
<li>DNF_Reference · 조회 시점의 게임 저작 문서와 실행본 해시가 {"같습니다" if matches["sameFileBytes"] else "다릅니다"}.</li></ul>
<h2>도구 호출과 응답</h2>
{"".join(sections)}
<details><summary><small>DNF_Reference · 비교</small>두 기록의 파일과 선택값이 같은가?</summary><pre>{show(matches)}</pre></details>
<footer>이 파일은 조회 시점의 사본입니다. 이후 결과는 list_results로 확인하고 id를 get_result에 전달하세요.</footer>
</main></body></html>""", encoding="utf-8")

