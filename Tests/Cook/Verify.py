"""격리한 문서와 실행 파일에서 저장, 게시, 복구를 검사한다. Python 표준 라이브러리만 사용한다."""
import argparse
import hashlib
import json
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
GAME = "Tool/Documents/game.json"
ACTIONS = "Tool/Documents/actionSequences.json"
RAIDS = "Tool/Documents/raidActions.json"
RUNTIME = "Data/runtime.json"
TIMELINE = "Data/actionSequences.json"
SERVER = "Cooked/Server/Data/runtime.json"
RECEIPT = "Cooked/receipt.json"
MANIFEST = "Manifest.json"
PENDING = "Tool/.local/pending.json"
REVISIONS = dict(game=GAME, actions=ACTIONS, raidDrafts=RAIDS, runtimeGame=RUNTIME, runtimeActions=TIMELINE)
CLIENT_DATA = [
    "runtime", "actionSequences", "actorMotions", "weaponLooks", "venusStages",
    "effectCatalog", "lobby", "soundCatalog", "uiImages", "winterActors",
]


def check(ok, label):
    if not ok:
        raise AssertionError(label)


def digest(content):
    return hashlib.sha256(content).hexdigest()


def encode(obj):
    return (json.dumps(obj, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


class Fixture:
    def __init__(self, root, executable):
        self.root = root
        # 검사 도중 프로젝트를 다시 빌드해도 원본 실행 파일을 잠그지 않는다.
        (root / "Bin/ShaderFiles").mkdir(parents=True)
        self.exe = root / "Bin/Cook.exe"
        shutil.copyfile(executable, self.exe)
        for stub in ("ClientEditor.exe", "Client.exe", "Chat.exe", "Engine.dll",
                     "ShaderFiles/Shader_VtxTex.cso", "Launcher.exe", "Server.exe"):
            (root / "Bin" / stub).write_bytes(stub.encode("ascii"))

        # 게시기나 복구 코드에 오류가 있어도 작업 폴더의 파일을 바꿀 수 없도록 사본만 사용한다.
        for name in ("Resource", "Assets"):
            shutil.copytree(ROOT / name, root / name, copy_function=shutil.copyfile)
        for name in ("Data", "Tool/Documents"):
            (root / name).mkdir(parents=True)
            for source in (ROOT / name).glob("*.json"):
                shutil.copyfile(source, root / name / source.name)

    def read(self, path):
        return json.loads((self.root / path).read_bytes())

    def write(self, path, obj):
        (self.root / path).write_bytes(encode(obj))

    def sha(self, path):
        file = self.root / path
        return digest(file.read_bytes()) if file.is_file() else "missing"

    def state(self):
        return {key: self.sha(path) for key, path in REVISIONS.items()}

    def product(self):
        paths = [RUNTIME, TIMELINE, MANIFEST]
        paths.extend(p.relative_to(self.root).as_posix() for p in (self.root / "Cooked").rglob("*") if p.is_file())
        return {path: self.sha(path) for path in paths}

    def command(self, command, *args, reject=None):
        result = subprocess.run(
            [str(self.exe), command, *args], cwd=self.root, capture_output=True, timeout=180,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        reason = result.stderr.decode("utf-8", errors="replace").strip()
        if reject is not None:
            check(result.returncode != 0 and reject in reason, f"{command} 거절 사유 오류 ({reject}) · {reason}")
            return None
        check(result.returncode == 0, f"{command} 실행 실패 · {reason}")
        value = json.loads(result.stdout)
        if command in ("check", "save", "recover", "publish", "stage-release"):
            check(value == {"ok": True, **self.state()}, f"{command} 응답과 디스크 리비전 불일치")
        return value

    def save(self, revisions, reject=None):
        return self.command("save", "candidate-game.json", "candidate-actions.json",
                            revisions["game"], revisions["actions"], reject=reject)

    def publish(self, revisions, reject=None):
        return self.command("publish", revisions["game"], revisions["actions"],
                            revisions["runtimeGame"], revisions["runtimeActions"], reject=reject)


def expected_hits(book):
    """편집 문서의 트랙 순서와 반열린 교집합으로 서버의 배치 순서를 독립적으로 구한다."""
    hits = []
    jobs = ["character/breaker", "character/diver", "character/keeper"]
    for action in book["actions"]:
        cues = {cue["id"]: cue for cue in action["tracks"]}
        for cue in action["tracks"]:
            if "colliderId" not in cue:
                continue
            collider = cues[cue["colliderId"]]
            start, end = max(cue["start"], collider["start"]), min(cue["end"], collider["end"])
            check(start < end, action["id"] + " · 빈 타격 구간")
            quad = dict(collider["quad"])
            if quad["anchor"].startswith("cue:"):
                parent = cues[quad["anchor"][4:]]
                quad.update(anchor="cast", dx=quad["dx"] + (parent["x"] - 320) / 25,
                            dy=quad["dy"] + (parent["y"] - 240) / 15)
            hits.append(dict(effectId=action["skillEffectId"], job=jobs.index(action["owner"]),
                             start=start, end=end, **quad, percent=cue["percent"]))
    return hits


def verify_cooked(f):
    game, book = f.read(RUNTIME), f.read(TIMELINE)
    hits = expected_hits(book)
    check(game.get("playerHits", []) == hits, "실행본의 타격 순서, 좌표 또는 배율 불일치")
    keys = ("version", "classes", "items", "enhancement", "bossRewards", "market", "maps", "monsters",
            "patterns", "period", "skillEffects", "tree", "extraSkills", "neoAwakening", "playerHits", "harborPatterns")
    expected = {key: game[key] for key in keys if key in game}
    hidden = {"ready", "impact", "source", "boss", "targetName"}
    if "venusPatterns" in game:
        expected["venusPatterns"] = [
            {k: v for k, v in row.items() if k not in hidden} for row in game["venusPatterns"]
        ]
    expected["chat"] = {key: game["chat"][key] for key in ("maxCharacters", "cooldownTicks")}
    check(f.read(SERVER) == expected, "서버용 필드 또는 타격표 불일치")

    files = {SERVER: f.sha(SERVER)}
    for pattern in ("front", "scatter"):
        path = f"Resource/Paradox/Vanitas/{pattern}.json"
        files["Cooked/Server/" + path] = f.sha(path)
    for name in CLIENT_DATA:
        path = f"Data/{name}.json"
        files["Cooked/Client/" + path] = f.sha(path)
    for path, sha in files.items():
        check(sha != "missing" and f.sha(path) == sha, path + " 사본 불일치")
    check(f.read(RECEIPT) == dict(version=1, revision=digest(encode(files)), files=files), "게시 영수증 해시 불일치")
    return len(hits)


def verify_manifest(f):
    manifest = f.read(MANIFEST)
    client = {row["path"]: row["sha256"] for row in manifest["files"]}
    tools = {row["path"]: row["sha256"] for row in manifest["studio"]["files"]}
    for path in (RUNTIME, TIMELINE, "Bin/Client.exe", "Resource/Raid/venus/idle.png"):
        check(client.get(path) == f.sha(path) and path not in tools, path + " 실행용 목록 오류")
    for path in ("Bin/Cook.exe", "Bin/ClientEditor.exe", "Resource/Raid/michaela/idle.png"):
        check(tools.get(path) == f.sha(path) and path not in client, path + " 편집기 목록 오류")
    check(not any(p.endswith(".mjs") for p in (*client, *tools)), "설치 목록에 Node 스크립트가 남았습니다.")


def verify_recovery(f):
    # 하나는 교체된 상태이고 다른 하나는 아직 원본이다. 외부 변경이 있으면 복구도 멈춰야 한다.
    backup = "Tool/Backups/rollback-test"
    (f.root / backup).mkdir(parents=True)
    original = f.state()
    entries = []
    for i, path in enumerate((GAME, ACTIONS)):
        name = f"{i}-{Path(path).name}"
        shutil.copyfile(f.root / path, f.root / backup / name)
        entries.append(dict(file=path, name=name, before=f.sha(path), after=digest(encode({"partial": i}))))
    f.write(PENDING, dict(backup=backup, entries=entries))
    f.write(GAME, {"partial": 0})
    f.write(ACTIONS, {"external": True})
    f.command("recover", reject="복구 충돌")
    check(f.read(ACTIONS) == {"external": True} and f.read(GAME) == {"partial": 0}, "충돌 시 외부 변경 보존 실패")
    shutil.copyfile(f.root / backup / entries[1]["name"], f.root / ACTIONS)
    f.command("recover")
    check(f.state() == original and not (f.root / PENDING).exists(), "중단된 작업 복구 실패")


def verify_skill_defaults(f):
    # 빈 액션 목록에서 최초 배치하고 두 번째 실행은 사용자가 고친 내용을 보존해야 한다.
    prior = f.product()
    f.write(ACTIONS, {"version": 1, "actions": []})
    empty = f.sha(ACTIONS)
    check(f.command("add-skills") == {"added": 47, "actions": 47, "saved": False}, "최초 배치 개수 오류")
    check(f.sha(ACTIONS) == empty, "미리보기에서 액션 문서를 저장했습니다.")
    check(f.command("add-skills", "--save") == {"added": 47, "actions": 47, "saved": True}, "초기 배치 저장 실패")
    book = f.read(ACTIONS)
    hits = expected_hits(book)
    check(len(hits) == 233 and all(row["end"] == row["start"] + 1 for row in hits), "최초 타격 구간 오류")
    check([h["start"] for h in hits if h["job"] == 0 and h["effectId"] == "q"] == [8, 18, 27, 35],
          "기본 브레이커 Q의 네 타격이 다릅니다.")
    for action in book["actions"]:
        weight = sum(cue.get("percent", 0) for cue in action["tracks"])
        check(weight == 100, action["id"] + " 타격 배율 합계 오류")
    book["actions"][0]["name"] = "편집한 최초 동작"
    f.write(ACTIONS, book)
    edited = f.sha(ACTIONS)
    check(f.command("add-skills", "--save")["added"] == 0, "이미 등록한 스킬 중복")
    check(f.sha(ACTIONS) == edited and f.product() == prior, "반복 배치에서 저작본 또는 실행본 변경")
    print("Skill defaults OK · 47개 액션, 233개 타격, 반복 배치")


def verify_publish(f):
    original = f.command("recover")
    f.command("check")
    verify_recovery(f)
    f.command("stage-release")
    verify_cooked(f)
    before = f.product()

    game, book = f.read(GAME), f.read(ACTIONS)
    game["tree"]["base"]["skill"]["damage"] += 1
    game["playerHits"] = [{"stale": True}]
    q = next(a for a in book["actions"] if a["id"] == "breaker.q")
    q["name"] = "격리 검사 · 네 번째 타격"
    tracks = {t["id"]: t for t in q["tracks"]}
    hit, area = tracks["hit4"], tracks["contact4"]
    hit.update(start=35, end=39, percent=125)
    area.update(start=37, end=41)
    tracks["skill"].update(x=370, y=225)
    area["quad"].update(anchor="cue:skill", dx=.25, dy=-.5)
    f.write("candidate-game.json", game)
    f.write("candidate-actions.json", book)

    # Windows에서 두 번째 대상의 교체만 실패시켜 이미 바뀐 첫 파일도 원래로 돌아오는지 본다.
    target = f.root / ACTIONS
    target.chmod(stat.S_IREAD)
    try:
        f.save(original, reject="파일 교체 실패")
    finally:
        target.chmod(stat.S_IREAD | stat.S_IWRITE)
    check(f.state() == {k: original[k] for k in REVISIONS} and not (f.root / PENDING).exists(), "다중 파일 저장 롤백 실패")

    saved = f.save(original)
    del game["playerHits"]
    check(f.read(GAME) == game and f.read(ACTIONS) == book, "저작 문서의 변경 또는 타격표 제거 실패")
    check(before == f.product(), "저장만 했는데 실행본이 변경되었습니다.")
    f.save(original, reject="변경 감지")
    f.publish(original, reject="변경 감지")

    area["start"] = hit["end"]
    f.write("candidate-actions.json", book)
    f.save(saved, reject="겹치지")
    check(f.state() == {k: saved[k] for k in REVISIONS} and before == f.product(), "거절된 저장이 파일을 변경했습니다.")
    area["start"] = 37

    # Apply 전의 편집본은 저장할 수 있지만 게시 시에는 서버 패턴과 일치해야 한다.
    boss = next(a for a in book["actions"] if a["id"] == "michaela.tide")
    impact = next(t for t in boss["tracks"] if t["role"] == "impact")
    impact["start"] += 1
    f.write("candidate-actions.json", book)
    unapplied = f.save(saved)
    f.publish(unapplied, reject="impact.start")
    check(before == f.product(), "보스 판정 불일치로 거절된 게시가 기존 파일을 변경했습니다.")
    impact["start"] -= 1
    f.write("candidate-actions.json", book)
    saved = f.save(unapplied)

    published = f.publish(saved)
    check(f.read(RUNTIME) == {**game, "playerHits": expected_hits(book)}, "게임 실행본 불일치")
    check(f.read(TIMELINE) == book, "게시한 액션 문서 불일치")
    count = verify_cooked(f)
    verify_manifest(f)
    f.command("check")

    first = f.product()
    backups = set((f.root / "Data/Backups").glob("*"))
    f.publish(saved, reject="변경 감지")
    check(f.publish(published) == published and first == f.product(), "같은 원본을 다시 게시한 결과가 다릅니다.")
    check(backups == set((f.root / "Data/Backups").glob("*")), "변경이 없는 게시에서 백업을 생성했습니다.")
    check(not (f.root / PENDING).exists(), "복구 기록이 남았습니다.")
    print(f"Cook OK · 타격 {count}개, 저장·게시 분리, 충돌 거절, 복구, 롤백, 서버·클라이언트 사본, 반복 게시")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path, default=ROOT / "Bin/Cook.exe")
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="dnf-cook-test-") as folder:
        f = Fixture(Path(folder), executable)
        verify_publish(f)
        verify_skill_defaults(f)


if __name__ == "__main__":
    main()
