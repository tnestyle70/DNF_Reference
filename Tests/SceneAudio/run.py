"""제품 빌드·창·서버 없이 XAudio2와 SceneAudio의 프레임 중복·정리를 검사한다."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import wave

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def check_resources():
    catalog = json.loads((ROOT / "Assets/장면_음원_출처.json").read_text(encoding="utf-8-sig"))
    music = json.loads((ROOT / "Assets/장면_배경음악_출처.json").read_text(encoding="utf-8-sig"))
    catalog.update(music)
    folder = ROOT / "Resource"
    clips = {p.relative_to(folder).as_posix() for group in ("SceneAudio", "Music")
             for p in (folder / group).glob("*.wav")}
    if not clips or clips != set(catalog):
        raise ValueError(f"장면 음원 목록 불일치 {sorted(clips ^ set(catalog))}")
    for name, row in catalog.items():
        path = folder / name
        if sha256(path.read_bytes()).hexdigest() != row["sha256"]:
            raise ValueError(f"등록된 SHA-256과 다릅니다. {name}")
        with wave.open(str(path), "rb") as sound:
            fmt = sound.getframerate(), sound.getnchannels(), sound.getnframes(), sound.getsampwidth()
            if fmt != (row["rate"], row["channels"], row["frames"], 2):
                raise ValueError(f"PCM 정보 불일치 {name}")
            if name in music:
                if not row["segments"] or fmt[1] != 2 or not 5 * fmt[0] < fmt[2] < 600 * fmt[0]:
                    raise ValueError(f"반복 음악 구간 불일치 {name}")
    print(f"PASS catalog: {len(clips)} WAV files, SHA-256, rate, channels, frames and PCM16", flush=True)


def prepare(scratch):
    # 임시 헤더에만 관찰자를 추가한다. 제품 소스와 헤더 및 프로젝트 파일은 그대로 둔다.
    engine = ROOT / "Engine/Private"
    header = (engine / "SoundManager.h").read_text(encoding="utf-8-sig")
    marker = "class CSoundManager final\n{"
    if header.count(marker) != 1:
        raise ValueError("CSoundManager 선언을 확인하세요.")
    (scratch / "SoundManager.h").write_text(
        header.replace(marker, marker + "\n\tfriend class CProbeGame;"), encoding="utf-8")
    shutil.copy2(engine / "SoundManager.cpp", scratch)
    # 오염 표본은 임시 폴더에만 만든다. 정상 경로는 실제 Resource에서 mmio로 읽는다.
    with wave.open(str(scratch / "valid.wav"), "wb") as sound:
        sound.setparams((1, 2, 48000, 0, "NONE", ""))
        sound.writeframes(b"\x00\x00" * 4800)
    valid = (scratch / "valid.wav").read_bytes()
    (scratch / "cut.wav").write_bytes(valid[:-8])
    for key, offset, fmt, value in [
        ("float", 20, "H", 3), ("channels", 22, "H", 0), ("rate", 24, "I", 0),
        ("average", 28, "I", 123), ("align", 32, "H", 3), ("bits", 34, "H", 8),
        ("empty", 40, "I", 0), ("odd", 40, "I", 3),
        ("short-riff", 4, "I", len(valid) - 10), ("overrun", 40, "I", 9602),
    ]:
        damaged = bytearray(valid)
        struct.pack_into("<" + fmt, damaged, offset, value)
        (scratch / f"{key}.wav").write_bytes(damaged)


def build(scratch):
    finder = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = subprocess.check_output([finder, "-latest", "-prerelease", "-products", "*", "-requires",
                                  "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                                  "installationPath"], encoding="utf-8").strip()
    vcvars = Path(vs) / "VC/Auxiliary/Build/vcvars64.bat"
    if not vcvars.is_file():
        raise FileNotFoundError(vcvars)
    include = [scratch, *(ROOT / x for x in ("Client/Public", "Engine/Public", "Engine/Private",
                                               "Core/Public", "Shared/Public", "External/nlohmann"))]
    args = ["/nologo", "/std:c++20", "/permissive-", "/EHsc", "/W4", "/utf-8", "/MD", "/bigobj",
            "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE",
            *["/I" + str(p) for p in include], HERE / "Probe.cpp", scratch / "SoundManager.cpp",
            "/Fe:Probe.exe", "/link", "winmm.lib", "xaudio2.lib", "ole32.lib", "imm32.lib", "user32.lib"]
    (scratch / "build.rsp").write_text(subprocess.list2cmdline(args), encoding="utf-16")
    (scratch / "build.cmd").write_text(
        '@echo off\ncall "%AUDIO_VCVARS%" >nul || exit /b 1\ncl @build.rsp\nexit /b %errorlevel%\n',
        encoding="ascii")
    subprocess.run(["cmd", "/d", "/c", "build.cmd"], cwd=scratch, check=True,
                   env={**os.environ, "AUDIO_VCVARS": str(vcvars)})


if __name__ == "__main__":
    check_resources()
    with tempfile.TemporaryDirectory(prefix="DNF-scene-audio-") as tmp:
        work = Path(tmp)
        prepare(work)
        build(work)
        subprocess.run([work / "Probe.exe", work], cwd=ROOT, check=True, timeout=60)
