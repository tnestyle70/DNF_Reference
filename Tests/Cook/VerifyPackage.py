"""임시 설치본에서 C++ Cook.exe의 패키지 생성과 독립 검증을 확인한다. Python 표준 라이브러리만 사용한다."""
import argparse
import hashlib
import json
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
FRONT = "Resource/Paradox/Vanitas/front.json"
SCATTER = "Resource/Paradox/Vanitas/scatter.json"
SERVER_FILES = {"Bin/Server.exe", "Data/runtime.json", FRONT, SCATTER}
CLIENT_DATA = {
    "Data/" + name + ".json" for name in (
        "runtime", "actionSequences", "actorMotions", "weaponLooks", "venusStages",
        "effectCatalog", "lobby", "soundCatalog", "uiImages", "winterActors",
    )
}
CLIENT_BIN = {"Bin/Client.exe", "Bin/Chat.exe", "Bin/Engine.dll", "Bin/ShaderFiles/Shader_VtxTex.cso"}
POINTER = "Packages/current.json"
RECEIPT = "Cooked/receipt.json"


def check(valid, label):
    if not valid:
        raise AssertionError(label)


def read(path):
    return json.loads(path.read_bytes())


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(root, cook, server):
    # 독립 설치 검사는 실제 Server.exe를 실행한다. 다른 실행 파일은 배포 경로와 해시만 확인한다.
    for name in ("Bin/ShaderFiles", "Data", "Assets"):
        (root / name).mkdir(parents=True)
    shutil.copyfile(cook, root / "Bin/Cook.exe")
    shutil.copyfile(server, root / "Bin/Server.exe")
    for name in CLIENT_BIN | {"Bin/ClientEditor.exe", "Bin/Launcher.exe"}:
        (root / name).write_bytes(name.encode("ascii"))
    for name in CLIENT_DATA | {"Assets/브레이커_장비_출처.json"}:
        shutil.copyfile(ROOT / name, root / name)
    (root / "Data/unpublished.json").write_bytes(b"{}")

    # 효과 시트와 규칙은 검사기가 내용을 읽는다. 나머지는 파일 이름만 재현해
    # 원본에 링크를 걸지 않고도 두 버전을 작은 디스크 공간에서 검사한다.
    originals = {FRONT, SCATTER}
    for effect in read(root / "Data/effectCatalog.json")["effects"]:
        originals.add("Resource/" + effect["atlas"])
        if effect.get("bc7"):
            originals.add("Resource/" + effect["bc7"]["atlas"])

    for source in (ROOT / "Resource").rglob("*"):
        state = source.lstat()
        check(not stat.S_ISLNK(state.st_mode) and not (
            getattr(state, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
        ), "테스트 입력에 링크가 있습니다 · " + str(source))
        if not stat.S_ISREG(state.st_mode):
            continue
        relative = source.relative_to(ROOT)
        name = relative.as_posix()
        target = root / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        if name in originals:
            shutil.copyfile(source, target)
        else:
            target.write_bytes(name.encode("utf-8"))


def package(root, *args, reject=None):
    process = subprocess.run(
        [str(root / "Bin/Cook.exe"), "package", *args],
        cwd=root, capture_output=True, timeout=180,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    reason = process.stderr.decode("utf-8", errors="replace").strip()
    if reject is not None:
        check(process.returncode != 0 and reject in reason, f"패키지 거절 사유 오류 ({reject}) · {reason}")
        return None
    check(process.returncode == 0, "패키지 실행 실패 · " + reason)
    result = json.loads(process.stdout)
    check(result.pop("ok") is True and result["version"] == 1, "예상하지 못한 응답")
    revision = result["revision"]
    check(len(revision) == 64 and all(c in "0123456789abcdef" for c in revision), "잘못된 버전 경로")
    return result


def verify_delivery(root, release):
    folder = root / "Packages" / release["revision"]
    receipt = read(root / RECEIPT)
    check(read(root / POINTER) == release, "현재 버전과 응답 불일치")
    check(receipt["revision"] == release["cookedRevision"], "게시 영수증 불일치")
    for role in ("Server", "Client"):
        target = folder / role
        manifest = target / "Manifest.json"
        check(sha(manifest) == release["manifests"][role], role + " 목록 해시 불일치")
        doc = read(manifest)
        check(doc["role"] == role and doc["cookedRevision"] == receipt["revision"], role + " 게시 버전 오류")
        names = [item["path"] for item in doc["files"]]
        actual = sorted(p.relative_to(target).as_posix() for p in target.rglob("*") if p.is_file() and p != manifest)
        check(names == actual, role + " 실제 파일과 목록 불일치")
        if role == "Server":
            check(set(names) == SERVER_FILES, "서버에 필요하지 않은 파일이 포함됐거나 필수 파일 누락")
            server = read(target / "Data/runtime.json")
            check("ui" not in server and "effect" not in server and
                  set(server["chat"]) == {"maxCharacters", "cooldownTicks"}, "서버 데이터 필터 오류")
        else:
            check({name for name in names if not name.startswith("Resource/")} == CLIENT_BIN | CLIENT_DATA,
                  "클라이언트 실행 파일·데이터 구성 오류")
            check({FRONT, SCATTER, "Resource/Raid/michaela/idle.png"}.isdisjoint(names), "서버·편집기 파일 유입")
            check({"Resource/Raid/michaela/portrait.png", "Resource/Raid/venus/idle.png",
                   "Resource/Paradox/Vanitas/body.png"}.issubset(names), "클라이언트 전투 자원 누락")

        for item in doc["files"]:
            name = item["path"]
            source = root / ("Cooked/Server/Data/runtime.json" if role == "Server" and name == "Data/runtime.json" else name)
            check(sha(source) == item["sha256"] == sha(target / name), name + " 원본·목록·사본 해시 불일치")


def verify(root):
    first = package(root)
    verify_delivery(root, first)
    check(package(root, "--verify") == first, "현재 배포본 검증 실패")
    package(root, "--verify", "../", reject="버전 번호")
    (root / "Resource/Raid/michaela/idle.png").write_bytes(b"changed preview")
    (root / "Bin/ClientEditor.exe").write_bytes(b"changed editor")
    check(package(root) == first, "편집용 파일만 바꿨는데 제품 버전이 달라졌습니다.")

    # 바니타스 두 패턴이 겹치거나 범위를 벗어나면 이전 영수증과 배포 포인터가 남아야 한다.
    before = sha(root / POINTER), sha(root / RECEIPT)
    path = root / FRONT
    original = path.read_bytes()
    for patch, message in (({"startTick": 100}, "바니타스"), ({"periodTicks": 239}, "바니타스"),
                           ({"afterglowTicks": 60}, "바니타스"), ({"halfWidthCells": 0}, "판정 폭")):
        path.write_text(json.dumps({**json.loads(original), **patch}), encoding="utf-8")
        package(root, reject=message)
        check(before == (sha(root / POINTER), sha(root / RECEIPT)), "잘못된 패턴이 기존 게시물을 변경했습니다.")
    path.write_bytes(original)

    (root / "Bin/Engine.dll").write_bytes(b"changed DLL")
    second = package(root)
    check(second["revision"] != first["revision"] and second["cookedRevision"] == first["cookedRevision"],
          "바이너리 버전과 전투 데이터의 버전이 분리되지 않았습니다.")
    verify_delivery(root, second)
    pointer = sha(root / POINTER)

    # 원본 실행 데이터를 지운 임시 환경에서도 각 설치본만으로 서버를 검증해야 한다.
    runtime = root / "Data/runtime.json"
    data = runtime.read_bytes()
    runtime.unlink()
    check(package(root, "--verify") == second, "독립 설치본 검증 실패")
    check(package(root, "--verify", first["revision"]) == first, "이전 설치본 검증 실패")
    package(root, reject="Data/runtime.json")
    check(sha(root / POINTER) == pointer, "실행본 누락 후 현재 버전이 바뀌었습니다.")
    runtime.write_bytes(data)

    engine = root / "Packages" / second["revision"] / "Client/Bin/Engine.dll"
    engine.write_bytes(b"corrupt")
    package(root, "--verify", reject="Client Manifest.json")
    package(root, reject="Client Manifest.json")
    check(engine.read_bytes() == b"corrupt" and sha(root / POINTER) == pointer, "손상된 버전을 덮어썼습니다.")
    check(package(root, "--verify", first["revision"]) == first, "이전 설치본이 훼손됐습니다.")
    check({f.name for f in (root / "Packages").iterdir()} == {"current.json", first["revision"], second["revision"]},
          "예상하지 못한 버전 또는 임시 폴더가 남았습니다.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cook", nargs="?", type=Path, default=ROOT / "Bin/Cook.exe")
    parser.add_argument("server", nargs="?", type=Path, default=ROOT / "Bin/Server.exe")
    args = parser.parse_args()
    base = Path(tempfile.gettempdir()).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="dnf-native-package-", dir=base) as path:
        root = Path(path).resolve(strict=True)
        check(root.parent == base and root.name.startswith("dnf-native-package-"), "임시 검사 폴더 경로 오류")
        prepare(root, args.cook.resolve(strict=True), args.server.resolve(strict=True))
        verify(root)
    print("Package OK · 역할별 파일과 해시, 서버 독립 기동, 버전 재사용, 이전 버전 검증, 실패 시 게시물 보존")


if __name__ == "__main__":
    main()
