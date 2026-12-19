"""저장소의 새 Client 소스로 무창 WARP/서버 동작을 검사한다. Windows x64 Visual Studio C++ 도구가 필요하다."""
import argparse
import os
from pathlib import Path
import runpy
import shutil
import socket
import sqlite3
import struct
import threading
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def visual_studio():
    program_files = Path(os.environ["ProgramFiles(x86)"])
    vswhere = program_files / "Microsoft Visual Studio/Installer/vswhere.exe"
    path = subprocess.check_output([vswhere, "-prerelease", "-latest", "-products", "*",
                                    "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                                    "-property", "installationPath", "-utf8"], encoding="utf-8").strip()
    if not path:
        raise RuntimeError("Visual Studio x64 C++ 도구를 찾을 수 없습니다.")
    return Path(path)


def compiler_environment(vs):
    vcvars = vs / "VC/Auxiliary/Build/vcvars64.bat"
    command = f'call "{vcvars}" >nul && set'
    raw = subprocess.check_output(f'"{os.environ["COMSPEC"]}" /d /c {command}', encoding="mbcs", errors="replace")
    return {key.upper(): value for line in raw.splitlines() if "=" in line and not line.startswith("=")
            for key, value in [line.split("=", 1)]}


def build_product(vs, configuration, project):
    msbuild = vs / "MSBuild/Current/Bin/amd64/MSBuild.exe"
    subprocess.run([msbuild, ROOT / project, "/nologo", "/v:minimal", "/m:2", "/p:Platform=x64",
                    "/p:Configuration=" + configuration, "/p:CL_MPCount=3"], cwd=ROOT, check=True)


def compile_test(name, configuration, tmp, env, use_runtime=False):
    binary = ROOT / "Build/Bin" / configuration
    objdir = ROOT / "Build/Obj/Client" / configuration
    common = ["/nologo", "/EHsc", "/std:c++20", "/permissive-", "/utf-8", "/W4",
              "/DUNICODE", "/D_UNICODE", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX",
              "/MDd" if configuration == "Debug" else "/MD"]
    includes = ["Engine/Public", "Engine/Private", "Core/Public", "Client/Public", "Shared/Public", "External/nlohmann"]
    args = common + ["/I" + str(ROOT / p) for p in includes]
    exe = tmp / (name + ".exe")
    if name == "MovieFrames":
        args += [str(HERE / "MovieFrames.cpp"), str(ROOT / "Engine/Private/MoviePlayer.cpp"), "/Fe:" + str(exe),
                 "/link", "mfplat.lib", "mf.lib", "mfreadwrite.lib", "mfuuid.lib", "oleaut32.lib", "ole32.lib",
                 "d3d11.lib", "shlwapi.lib"]
    else:
        sources = {p.stem for p in (ROOT / "Client/Private").glob("*.cpp")} - {"MainApp"}
        client_objects = [str(p) for p in sorted(objdir.glob("*.obj")) if p.stem in sources]
        if use_runtime:
            # ClientEditor에서 실제로 링크하는 정적 라이브러리로 같은 입력과 서버 응답을 검사한다.
            client_objects = [str(binary / "ClientRuntime.lib")]
        if not client_objects:
            raise RuntimeError(f"Client 기본 빌드의 중간 파일을 찾지 못했습니다: {objdir}")
        # WindowFlow와 같은 임시 friend 헤더로만 무창 WARP 렌더 대상과 제출 목록을 확인한다.
        fixture = runpy.run_path(str(ROOT / "Tests/Harness/WindowFlow/run.py"))
        headers = fixture["prepare_headers"](ROOT, tmp)
        args.insert(0, "/I" + str(headers))
        engine_sources, engine_objects = fixture["engine_fixture_inputs"](ROOT, configuration)
        args += [str(HERE / "SelectionFlow.cpp"), *map(str, engine_sources),
                 "/Fe:" + str(exe), "/link", "/DEBUG:FULL", "/INCREMENTAL",
                 *client_objects, *map(str, engine_objects), "d2d1.lib", "dwrite.lib", "windowscodecs.lib",
                 "dinput8.lib", "dxguid.lib", str(binary / "Shared.lib"), str(binary / "Engine.lib"),
                 "d3d11.lib", "dxgi.lib", "user32.lib", "gdi32.lib", "ole32.lib", "imm32.lib", "ws2_32.lib",
                 "shell32.lib", "shlwapi.lib", "winmm.lib", "comdlg32.lib"]
        shutil.copy2(binary / "Engine.dll", tmp)
        shutil.copytree(binary / "ShaderFiles", tmp / "ShaderFiles")
    rsp = tmp / "compile.rsp"
    rsp.write_text("\n".join(subprocess.list2cmdline([value]) for value in args), encoding="utf-8-sig")
    subprocess.run([shutil.which("cl.exe", path=env["PATH"]), "@" + str(rsp)], cwd=tmp, env=env, check=True)
    return exe


def run_timeout(exe):
    def receive(peer, size):
        data = bytearray()
        while len(data) < size:
            part = peer.recv(size-len(data))
            if not part:
                break
            data.extend(part)
        return bytes(data)
    # HELLO만 응답하고 실제 로그인 후속 요청을 받아 보관하는 격리 피어.
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        listener.settimeout(12)
        def peer():
            with listener.accept()[0] as client:
                client.settimeout(12)
                size, message, version = struct.unpack("<IHH", receive(client, 8))
                assert message == 1
                body = receive(client, size-8)
                client.sendall(struct.pack("<IHH", size, 2, version)+body)
                while client.recv(4096):
                    pass
        worker = threading.Thread(target=peer, daemon=True)
        worker.start()
        subprocess.run([exe, str(listener.getsockname()[1]), "timeout"], cwd=ROOT, check=True, timeout=15)
        worker.join(2)


def run_selection(exe, configuration, server, screenshots, vanitas=False):
    if server is None:
        server = ROOT / ("Bin/Debug/Server.exe" if configuration == "Debug" else "Bin/Server.exe")
    # 실행 파일과 같은 임시 폴더에 새로 만든 저장소만 사용한다.
    database = exe.parent / "paradox.sqlite"
    if vanitas and database.exists():
        raise FileExistsError(database)
    args = [str(server), "--host", "127.0.0.1", "--tcp-port", "0", "--udp-port", "0", "--db", str(database) if vanitas else ":memory:",
            "--data", str(ROOT / "Data/runtime.json")]
    with subprocess.Popen(args, cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          env={**os.environ, "VOYAGE_LAUNCHER": "1"}, creationflags=subprocess.CREATE_NO_WINDOW) as process:
        try:
            ready = process.stdout.readline().decode("utf-8").strip().split()
            if len(ready) != 4 or ready[0] != "READY" or ready[1] != "127.0.0.1":
                raise RuntimeError(f"격리 서버 준비 실패: {ready}")
            env = os.environ.copy()
            if screenshots:
                screenshots.mkdir(parents=True, exist_ok=False)
                env["SELECTIONFLOW_SCREENSHOTS"] = str(screenshots.resolve())
                print("WARP PNG", screenshots.resolve(), flush=True)
            command = [exe, ready[2]]
            if vanitas:
                # 이전 4비트와 추가 5층을 함께 기록한다. 2구역 전투는 새 서버의 실제 입장 응답을 쓴다.
                db = sqlite3.connect(database.as_uri() + "?mode=rw", uri=True)
                try:
                    with db:
                        db.execute("INSERT INTO paradox(realm,account,cleared) VALUES('cain','p1',15)")
                        db.execute("INSERT INTO paradox_route(realm,account,fifth,last_gate,legacy_rules) "
                                   "VALUES('cain','p1',1,0,0)")
                finally:
                    db.close()
                command.append("vanitas")
            seconds = 420 if env.get("SELECTIONFLOW_SEQUENCE") else 90
            subprocess.run(command, cwd=ROOT, env=env, check=True, timeout=seconds)
        finally:
            if process.poll() is None:
                try:
                    process.communicate(b"stop\n", timeout=8)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.communicate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", choices=["selection", "window-sizes", "vanitas", "movie", "all"])
    parser.add_argument("--configuration", choices=["Debug", "Release"], default="Release")
    parser.add_argument("--server", type=Path, help="다른 위치의 G03 이상 서버 실행 파일")
    parser.add_argument("--use-built", action="store_true", help="지정 구성의 기존 Client/Server 산출물을 사용")
    parser.add_argument("--runtime", action="store_true", help="ClientEditor와 같은 ClientRuntime.lib에 선택·전투 검사 연결")
    parser.add_argument("--screenshots", type=Path, help="스킬·결투장·월드맵·미궁의 무창 WARP PNG를 보관할 새 폴더")
    options = parser.parse_args()
    vs = visual_studio()
    env = compiler_environment(vs)
    if options.test != "movie" and not options.use_built:
        build_product(vs, options.configuration, "Client/Default/Client.vcxproj")
        if options.test != "window-sizes" and not options.server:
            build_product(vs, options.configuration, "Server/Default/Server.vcxproj")
    for test in (["selection", "vanitas", "movie"] if options.test == "all" else [options.test]):
        with tempfile.TemporaryDirectory(prefix="dnf-client-flow-") as folder:
            tmp = Path(folder)
            if test in ("selection", "window-sizes", "vanitas"):
                exe = compile_test("SelectionFlow", options.configuration, tmp, env, options.runtime)
                if test in ("selection", "window-sizes"):
                    # 게임과 별개 프로세스에서 임시 프로필만 생성하고 읽는다.
                    profile = tmp / "window-profile"
                    profile.mkdir()
                    subprocess.run([exe, "--window-sizes"], cwd=profile, check=True, timeout=15)
                    if test == "window-sizes":
                        continue
                shots = options.screenshots
                if shots and options.test == "all" and test == "vanitas":
                    shots = shots / "live"
                run_selection(exe, options.configuration, options.server, shots, test == "vanitas")
                if test == "selection":
                    run_timeout(exe)
            else:
                exe = compile_test("MovieFrames", options.configuration, tmp, env)
                subprocess.run([exe, tmp / "sample.mp4"], cwd=tmp, check=True, timeout=30)


if __name__ == "__main__":
    main()
