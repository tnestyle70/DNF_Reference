"""Codex와 같은 stdio 명령으로 서버를 따로 시작하여 실제 MCP 응답을 검증한다."""
import asyncio
import json
import tomllib
from pathlib import Path

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client

from report import write_report

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


async def exercise(session):
    info = await session.initialize()
    tools = {tool.name for tool in (await session.list_tools()).tools}
    assert {"list_projects", "list_shaders", "inspect_shader", "inspect_json",
            "list_results", "get_result", "compare_results"} <= tools

    async def call(name, **params):
        reply = await session.call_tool(name, params)
        if reply.isError:
            raise RuntimeError(name + " " + reply.content[0].text)
        assert reply.structuredContent is not None, name
        return reply.structuredContent

    projects = await call("list_projects")
    inventory = {}
    for project in projects["projects"]:
        key = project["project"]
        inventory[key] = {}
        for kind in ("source", "binary"):
            rows = await call("list_shaders", project=key, kind=kind, limit=1)
            inventory[key][kind] = rows["total"]

    runs = {}

    async def shader(key, project, path, pass_name=""):
        runs[key] = await call("inspect_shader", project=project, path=path, pass_name=pass_name)
        return runs[key]["result"]

    async def document(key, project, name, pointer):
        runs[key] = await call("inspect_json", project=project, document=name, pointer=pointer)
        return runs[key]["result"]

    dnf = "DNF_Reference"
    source = await shader("sprite_source", dnf, "Engine/Bin/ShaderFiles/Shader_VtxTex.hlsl", "Default")
    sprite = await shader("sprite_binary", dnf, "Bin/ShaderFiles/Shader_VtxTex.cso", "Default")
    assert source["method"] == "source" and sprite["method"] == "compiled"
    sample = sprite["pixelTest"]
    if sample["executed"]:
        assert sample["passed"] and sample["actualRgba"] == sample["expectedRgba"]

    gtao = await shader("gtao", "WintersEngine", "Shaders/SSAO/GTAO_CS.hlsl")
    depth = await shader("depth", "LostArk", "Engine/Bin/Debug/Shader_GpuHiZCopy.cso")
    assert not depth["pixelTest"]["executed"]

    weight = await document("ny_weight", "NYPC", "mushroom_engine", "/ImmediateSwingWeight")
    await document("draft", dnf, "game", "/version")
    await document("runtime", dnf, "runtime_game", "/version")
    compare = await call("compare_results", first_id=runs["draft"]["id"], second_id=runs["runtime"]["id"])
    recent = await call("list_results", project=dnf, limit=10)
    assert any(row["id"] == runs["sprite_binary"]["id"] for row in recent["runs"])
    saved = await call("get_result", run_id=runs["sprite_binary"]["id"])
    assert saved == runs["sprite_binary"]

    for name, params in [
        ("inspect_shader", {"project": dnf, "path": "../DNF/hidden.hlsl"}),
        ("inspect_json", {"project": dnf, "document": "Save"}),
        ("inspect_json", {"project": "NYPC", "document": "mushroom_engine", "pointer": "/does-not-exist"}),
    ]:
        assert (await session.call_tool(name, params)).isError

    evidence = {
        "server": info.serverInfo.name,
        "protocol": info.protocolVersion,
        "tools": sorted(tools),
        "inventory": inventory,
        "examples": runs,
        "draftVsRuntime": compare,
    }
    output = ROOT / "out/ProjectMcp/examples.json"
    output.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print("MCP", info.protocolVersion, sorted(tools))
    print(inventory)
    print("Sprite", sample)
    print("GTAO", [e.get("numthreads") for e in gtao["analysis"]["entries"] if e.get("numthreads")])
    print("HiZ", depth["format"], depth["stages"][0]["profile"], "NYPC", weight["value"])
    print("History, comparison and three invalid requests OK")
    write_report(output.with_suffix('.html'), evidence)
    print(output, output.with_suffix('.html'))


async def main():
    config = tomllib.loads((HERE / "server.toml").read_text(encoding="utf-8"))["mcp_servers"]["game_projects"]
    params = StdioServerParameters(command=config["command"], args=config["args"], cwd=ROOT)
    async with asyncio.timeout(100):
        async with stdio_client(params) as (reader, writer):
            async with ClientSession(reader, writer) as session:
                await exercise(session)


if __name__ == "__main__":
    asyncio.run(main())

