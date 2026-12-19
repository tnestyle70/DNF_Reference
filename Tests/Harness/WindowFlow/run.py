"""빌드된 Client와 같은 구성의 오브젝트를 링크해 실제 서버, 입력, GPU 그리기 결과를 검사한다."""
from __future__ import annotations

from argparse import ArgumentParser
from pathlib import Path
import os
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FRIENDS = {
    "CChatWindow", "CGameInstance", "CInputDevice", "CFontManager", "CLevelManager", "CCharacterSelectScreen",
    "CGraphicDevice", "CLevelLobby", "CLobbyScreen", "CSpriteObject", "CLevelCombat", "CLevelRaid", "CLevelTraining",
    "CUIWorldMap", "CParadoxEntrance", "CLevelCharacterSelect", "CNetworkManager", "CLevelWorld", "CUIWindow", "CFieldOverlay", "CUIInventory", "CUIShop",
}


def prepare_headers(root: Path, scratch: Path) -> Path:
    """제품 멤버 배치와 접근 지정자를 유지한 채 테스트 소유자만 하나의 friend로 보이게 한다."""
    headers = scratch / "Include"
    headers.mkdir()
    for src_dir in ("Engine/Public", "Engine/Private", "Client/Public"):
        for src in (root / src_dir).glob("*.h"):
            code = src.read_text(encoding="utf-8-sig")
            name = "C" + src.stem
            if name in FRIENDS:
                regexp = rf"(\bclass\s+(?:ENGINE_DLL\s+)?{name}\b[^;{{}}]*\{{)"
                code, found = re.subn(regexp, r"\1\n    friend class ::CWindowFlowFixture;", code)
                if found != 1:
                    raise RuntimeError(f"{src}: fixture declaration {found}")
                code = "class CWindowFlowFixture;\n" + code
            (headers / src.name).write_text(code, encoding="utf-8")
    return headers


def engine_fixture_inputs(root: Path, config: str) -> tuple[list[Path], list[Path]]:
    # DLL로 내보낸 CPrototype과 shared_from_this가 중복되지 않게 네 구현은 검사 쪽에서 컴파일한다.
    # ObjectManager가 각 레벨의 Layer를 갱신하므로 두 구현은 함께 연결한다.
    private = root / "Engine/Private"
    sources = [private / (name + ".cpp") for name in ("Renderer", "PrototypeManager", "ObjectManager", "Layer")]

    folder = root / "Build/Obj/Engine" / config
    names = ("InputDevice", "FontManager", "GraphicDevice", "LevelManager", "PipeLine")
    return sources, [folder / (name + ".obj") for name in names]


def response(path: Path, args: list) -> None:
    lines = [subprocess.list2cmdline([str(arg)]) for arg in args]
    path.write_text("\n".join(lines) + "\n", encoding="utf-16")


def build_fixture(root: Path, scratch: Path, config: str, runtime: bool = False) -> Path:
    tools = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = subprocess.check_output([tools, "-latest", "-prerelease", "-products", "*", "-requires",
                                 "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                                 "installationPath"], text=True, encoding="utf-8").strip()
    vcvars = Path(vs) / "VC/Auxiliary/Build/vcvars64.bat"
    if not vcvars.is_file():
        raise FileNotFoundError(vcvars)
    headers = prepare_headers(root, scratch)
    shutil.copy2(root / "Chat/Public/ChatLink.h", headers)
    inc = [headers, root/"Client/Public", root/"Engine/Public", root/"Engine/Private", root/"Core/Public",
           root/"Shared/Public", root/"External/nlohmann"]
    crt = ["/MDd", "/D_DEBUG"] if config == "Debug" else ["/MD", "/DNDEBUG"]
    engine_sources, internals = engine_fixture_inputs(root, config)
    response(scratch / "compile.rsp", ["/nologo", "/EHsc", "/MP3", "/std:c++20", "/permissive-", "/W4", "/utf-8",
        "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE", *crt, *["/I"+str(p) for p in inc],
        "/c", HERE/"WindowFlow.cpp", HERE/"Windows.cpp", HERE/"LobbyCheck.cpp", HERE/"TextClipCheck.cpp",
        HERE/"SpriteCheck.cpp", HERE/"CharacterCheck.cpp", HERE/"VenusCheck.cpp", HERE/"EffectCheck.cpp", HERE/"ChatCheck.cpp",
        *engine_sources])
    objs = root / "Build/Obj"
    bins = root / "Build/Bin" / config
    # 이름을 바꾼 소스의 이전 obj가 남아 있어도 현재 게임 코드만 연결한다.
    client = sorted(objs / "Client" / config / (p.stem + ".obj") for p in (root/"Client/Private").glob("*.cpp"))
    if runtime:
        client = [bins / "ClientRuntime.lib"]
    if not client or not (bins/"Engine.dll").is_file():
        raise RuntimeError(f"먼저 {config} x64 Client와 Server를 빌드하세요.")
    compiled = [source.with_suffix(".obj").name for source in engine_sources]
    response(scratch / "link.rsp", ["/nologo", "/out:WindowFlow.exe", "/INCREMENTAL:NO", "WindowFlow.obj", "Windows.obj",
             "LobbyCheck.obj", "TextClipCheck.obj", "SpriteCheck.obj", "CharacterCheck.obj", "VenusCheck.obj",
             "EffectCheck.obj", "ChatCheck.obj", *compiled, *client, *internals,
             bins/"Shared.lib", bins/"Engine.lib", "d3d11.lib", "ole32.lib",
             "imm32.lib", "ws2_32.lib", "user32.lib", "gdi32.lib", "d2d1.lib", "dwrite.lib", "dxgi.lib", "dinput8.lib",
             "dxguid.lib", "windowscodecs.lib", "shell32.lib", "shlwapi.lib"])
    batch = scratch / "build.cmd"
    batch.write_text('@echo off\ncall "%WINDOWFLOW_VCVARS%" >nul || exit /b 1\ncl @compile.rsp || exit /b 1\nlink @link.rsp\nexit /b %errorlevel%\n', encoding="ascii")
    subprocess.run(["cmd", "/d", "/c", "build.cmd"], cwd=scratch, env={**os.environ, "WINDOWFLOW_VCVARS":str(vcvars)},
                   check=True)
    shutil.copy2(bins/"Engine.dll", scratch)
    shutil.copy2(bins/"Chat.exe", scratch)
    shutil.copytree(bins/"ShaderFiles", scratch/"ShaderFiles")
    return scratch / "WindowFlow.exe"


def run_fixture(exe: Path, server: Path, data: Path, scratch: Path, screenshots: bool = False, chat: bool = False,
                movement: bool = False) -> int:
    env = {**os.environ, "VOYAGE_LAUNCHER": "1"}
    env.pop("WINDOWFLOW_SCREENSHOTS", None)
    env.pop("WINDOWFLOW_CHAT", None)
    env.pop("WINDOWFLOW_MOVEMENT", None)
    if movement:
        env["WINDOWFLOW_MOVEMENT"] = "1"
    if chat:
        env["WINDOWFLOW_CHAT"] = "1"
    if screenshots:
        env["WINDOWFLOW_SCREENSHOTS"] = tempfile.mkdtemp(prefix="dnf-windowflow-images-")
        print("WindowFlow PNG:", env["WINDOWFLOW_SCREENSHOTS"], flush=True)
    shutil.copy2(HERE.parents[2] / "Assets/Bosses/Venus/Patterns/Tide.json", scratch / "VenusTide.json")
    links = []
    try:
        for name in ("Data", "Resource"):
            link=scratch/name
            subprocess.run(["powershell", "-NoProfile", "-Command",
                "New-Item -ItemType Junction -Path $env:WINDOWFLOW_LINK -Target $env:WINDOWFLOW_SOURCE | Out-Null"],
                env={**env, "WINDOWFLOW_LINK":str(link), "WINDOWFLOW_SOURCE":str(data/name)}, check=True,
                creationflags=subprocess.CREATE_NO_WINDOW)
            links.append(link)
        command = [server, "--host", "127.0.0.1", "--tcp-port", "0", "--udp-port", "0",
                   "--db", ":memory:", "--data", str(data/"Data/runtime.json")]
        p = subprocess.Popen(command, cwd=scratch, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            line = p.stdout.readline().decode().strip().split()
            if len(line)!=4 or line[0]!="READY":
                raise RuntimeError(f"서버 시작 실패 {line}")
            return subprocess.run([exe, line[2],line[3]], cwd=scratch, env=env,timeout=120 if screenshots else 75).returncode
        finally:
            if p.poll() is None:
                p.stdin.write(b"stop\n")
                p.stdin.flush()
                try:
                    p.communicate(timeout=12)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.communicate()
    finally:
        for link in links:
            os.rmdir(link)


def main() -> int:
    cli=ArgumentParser(description=__doc__)
    cli.add_argument("configuration",choices=("Debug","Release"),default="Release",nargs="?")
    cli.add_argument("--root",type=Path,default=HERE.parents[2])
    cli.add_argument("--server",type=Path)
    cli.add_argument("--data-root",type=Path)
    cli.add_argument("--runtime", action="store_true", help="ClientEditor가 링크하는 ClientRuntime.lib로 같은 입력과 화면을 검사합니다.")
    cli.add_argument("--movement", action="store_true", help="캐릭터 진입, 이동 보간과 수련장 키 입력을 검사합니다.")
    cli.add_argument("--chat", action="store_true", help="별도 Chat.exe 입력과 두 세션 간 실제 한글 왕복을 확인합니다.")
    cli.add_argument("--screenshots", action="store_true", help="마을, 내정보, 베누스와 제국기사 14키 연출을 검사하고 임시 폴더에 PNG로 남깁니다.")
    args=cli.parse_args()
    root=args.root.resolve()
    server=(args.server or root/("Bin/Debug" if args.configuration=="Debug" else "Bin")/"Server.exe").resolve()
    data=(args.data_root or root).resolve()
    with tempfile.TemporaryDirectory(prefix="dnf-windowflow-") as temp:
        scratch=Path(temp)
        exe=build_fixture(root,scratch,args.configuration,args.runtime)
        return run_fixture(exe,server,data,scratch,args.screenshots,args.chat,args.movement)


if __name__=="__main__":
    raise SystemExit(main())
