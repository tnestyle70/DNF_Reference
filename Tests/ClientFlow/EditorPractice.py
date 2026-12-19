"""제품을 다시 빌드하지 않고 F1 수련장·이펙트 흐름을 WARP에서 검사한다."""
from pathlib import Path
import os
import runpy
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def build_test(work):
    # WindowFlow의 임시 friend 헤더만 사용한다. 게임과 도구 코드는 같은 Release 빌드에서 가져온다.
    fixture = runpy.run_path(str(ROOT / "Tests/Harness/WindowFlow/run.py"))
    verify = runpy.run_path(str(HERE / "verify.py"))
    env = verify["compiler_environment"](verify["visual_studio"]())
    headers = fixture["prepare_headers"](ROOT, work)
    for file in (ROOT / "ClientEditor/Public").glob("*.h"):
        # Client_Defines.h가 원래 경로와 임시 경로에서 두 번 선언되지 않게 한다.
        code = file.read_text(encoding="utf-8-sig").replace('"../../Client/Public/', '"')
        if file.name == "ClientEditor.h":
            # 실제 관문 렌더러도 같은 View와 연습 세션을 찾도록 검사에서만 연결한다.
            code = code.replace("unique_ptr<View> m_View", "friend class ::CWindowFlowFixture;\n\tunique_ptr<View> m_View")
        (headers / file.name).write_text(code, encoding="utf-8")
    project = ET.parse(ROOT / "ClientEditor/Default/ClientEditor.vcxproj")
    objects = []
    for source in project.findall(".//{*}ClCompile[@Include]"):
        stem = Path(source.attrib["Include"]).stem
        if stem != "EditorMain":
            objects.append(ROOT / "out/ClientEditor/Release" / (stem + ".obj"))
    binary = ROOT / "Build/Bin/Release"
    engine_sources, internals = fixture["engine_fixture_inputs"](ROOT, "Release")
    objects.extend(internals)
    objects.append(ROOT / "Build/Obj/Engine/Release/SoundManager.obj")
    objects += [binary / lib for lib in ("ClientRuntime.lib", "Engine.lib", "Shared.lib")]
    for file in objects:
        if not file.is_file():
            raise RuntimeError(f"Release x64 통합 빌드가 필요합니다. 누락된 파일 {file}")
    include = ("Engine/Public", "Engine/Private", "Core/Public", "Client/Public", "Client/Private",
               "Shared/Public", "Server/Public", "Server/Private", "ClientEditor/Public",
               "External/nlohmann", "Tool/Studio/External/imgui")
    libs = ("d3d11 dxgi d3dcompiler dwmapi dwrite d2d1 imm32 bcrypt windowscodecs winmm xaudio2 ole32 shell32 "
            "ws2_32 shlwapi winsqlite3 user32 gdi32 dinput8 dxguid comdlg32").split()
    exe = work / "EditorPractice.exe"
    rsp = work / "compile.rsp"
    fixture["response"](rsp, [
        "/nologo", "/MP4", "/std:c++20", "/MD", "/EHsc", "/utf-8", "/bigobj", "/DNDEBUG", "/DUNICODE", "/D_UNICODE",
        "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN", "/I" + str(headers), *["/I" + str(ROOT / p) for p in include],
        HERE / "EditorPractice.cpp", *engine_sources, "/Fe:" + str(exe),
        "/link", "/INCREMENTAL:NO", *objects, *[name + ".lib" for name in libs]])
    subprocess.run([shutil.which("cl.exe", path=env["PATH"]), "@" + str(rsp)], cwd=work, env=env, check=True)
    shutil.copy2(binary / "Engine.dll", work)
    shutil.copytree(binary / "ShaderFiles", work / "ShaderFiles")
    return exe


def main():
    with tempfile.TemporaryDirectory(prefix="dnf-editor-practice-") as folder:
        work = Path(folder)
        exe = build_test(work)
        # 문서 복구도 임시 사본에만 수행한다. 대용량 이미지와 사운드는 WindowFlow처럼 읽기만 한다.
        for name in ("Data", "Assets", "Tool/Documents"):
            shutil.copytree(ROOT / name, work / name)
        shutil.copy2(ROOT / "Bin/Cook.exe", work / "Cook.exe")
        link = work / "Resource"
        subprocess.run(["powershell", "-NoProfile", "-Command",
                        "$ErrorActionPreference='Stop'; New-Item -ItemType Junction -Path $env:FLOW_LINK "
                        "-Target $env:FLOW_RESOURCE | Out-Null"],
                       env={**os.environ, "FLOW_LINK": str(link), "FLOW_RESOURCE": str(ROOT / "Resource")},
                       check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            subprocess.run([exe], cwd=work, check=True, timeout=120)
        finally:
            os.rmdir(link)


if __name__ == "__main__":
    main()
