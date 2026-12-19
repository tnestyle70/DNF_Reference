"""도구의 데이터, 패턴, 게시 검사. 모든 쓰기와 실행은 임시 사본에서만 수행한다."""
import argparse
import json
import math
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from copy import deepcopy
from pathlib import Path, PurePosixPath

sys.dont_write_bytecode = True
from Verify import ACTIONS, GAME, RAIDS, ROOT, RUNTIME, Fixture, check, digest, expected_hits


def cli(f, *args, reject=None):
    result = subprocess.run([str(f.exe), *args], cwd=f.root, capture_output=True, timeout=180,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    reason = result.stderr.decode("utf-8", errors="replace").strip()
    if reject is None:
        check(result.returncode == 0, f"{args} 실패 · {reason}")
    else:
        check(result.returncode == 1 and reason and re.search(reject, reason),
              f"{args} 거절 사유 오류 ({reject}) · {reason}")


DELETE = object()


def edit(source, path, value):
    data = deepcopy(source)
    row = data
    *fields, key = [int(k) if k.isdigit() else k for k in path.split(".")]
    for field in fields:
        row = row[field]
    if value is DELETE:
        del row[key]
    else:
        row[key] = value
    return data


def by_id(rows, name):
    return next(row for row in rows if row["id"] == name)


def verify_raids(f, game, motions):
    examples = ROOT / "Docs/손작성/데이터설계/예시"

    def example(path):
        return json.loads((examples / path).read_bytes())

    cli(f, "raid", "check")
    cli(f, "raid", "split", "Patterns")
    cli(f, "raid", "split", "Patterns", reject="폴더")
    revision = f.sha(RAIDS)
    patterns = {p.stem: f.read(p) for p in (f.root / "Patterns").glob("*.json")}
    dungeon, gates = example("Dungeons/venus.json"), f.read("Data/venusStages.json")["gates"]
    check([p["id"] for p in game["patterns"]] == ["tide", "sink"], "실행본 패턴")
    check(len(patterns) == 6 and len(gates) == len(dungeon["gates"]), "관문과 패턴 개수")
    check(sorted(patterns) == sorted(p for g in dungeon["gates"] for p in g["patterns"]), "관문별 패턴")
    for gate in dungeon["gates"]:
        view = next(g for g in gates if g["gate"] == gate["gate"])
        check((view["title"], view["phaseFolders"]) == (gate["displayName"], gate["phaseFolders"]), "관문 표시")
        for key in gate["patterns"]:
            check(patterns[key] == example(f"Patterns/{key}.json") and patterns[key]["owner"] == gate["owner"], key)

    cli(f, "raid", "stage", "Patterns", "candidate.json")
    cli(f, "raid", "stage", "Patterns", "candidate.json", reject=".")
    source = f.read(RAIDS)
    check(f.read("candidate.json") == source, "분리 후 재조립")
    doc = patterns[source["actions"][-1]["patternId"]]
    start = doc["stages"][0]
    invalid = [
        ("stages.0.durationMs", start["durationMs"] + 1),
        ("stages.0.effects.0.durationMs", start["effects"][0]["durationMs"] - 50),
        ("stages.0.effects.1.rotationDeg", 45), ("stages.1.effects.0.resource", "unknown"),
        ("stages.1.logic.0.colliderId", "missing"), ("stages.1.logic.0.damage", 0),
        ("stages.1.colliders.0.radiusCells", 33), ("stages.1.branches.0.next", "attack"),
        ("patternId", source["actions"][0]["patternId"]), ("owner", "boss/warden"),
    ]
    first = source["actions"][0]["patternId"]
    f.write(f"Patterns/{first}.json", edit(patterns[first], "displayName", "정상 변경"))
    for key, value in invalid:
        f.write(f"Patterns/{doc['patternId']}.json", edit(doc, key, value))
        cli(f, "raid", "stage", "Patterns", "invalid.json", reject=".")
        check(f.sha(RAIDS) == revision and f.sha("invalid.json") == "missing", key)
    sha = f.root / "Patterns/source.sha256"
    check(sha.read_text("ascii") == revision, "초안 해시")
    sha.write_text("old", encoding="ascii")
    cli(f, "raid", "stage", "Patterns", "stale.json", reject="변경")
    check(f.sha("stale.json") == "missing" and f.read("candidate.json") == source, "초안 보존")

    # 20Hz 편집기에서 100ms를 늦추면 배치의 시작과 끝만 2틱씩 늦어진다.
    original = (f.root / RAIDS).read_bytes()
    bloom = patterns["venus_bloom"]
    action = by_id(source["actions"], bloom["sourceActionId"])
    action["tracks"].reverse()
    action["memo"] = "작업 중 [1,2]"
    f.write(RAIDS, source)
    cli(f, "raid", "split", "수정")
    by_id(bloom["stages"][0]["effects"], "signature")["startMs"] += 100
    f.write("수정/venus_bloom.json", bloom)
    cli(f, "raid", "stage", "수정", "changed.json")
    box = by_id(action["tracks"], "signature")
    box["start"] += 2
    box["end"] += 2
    check(f.read("changed.json") == source and by_id(action["tracks"], "hit")["start"] == 48
          and by_id(action["tracks"], "hitbox")["end"] == 54, "배치 변경 시 판정과 트랙 순서 유지")
    (f.root / RAIDS).write_bytes(original)

    table = example("ActionMotions.json")
    actor = motions[table["characterId"]]
    # 수업 예시는 29개 자세를 조밀하게 번호 매겼다. 확장된 시트는 원본 그림 번호로 대조한다.
    originals = [10, 11, 12, 13, 14, 15, 16, 17, 32, 34, 35, 37, 39, 40, 42, 43, 46,
                 62, 63, 64, 65, 66, 67, 68, 77, 78, 80, 82, 83]
    for name, motion in table["motions"].items():
        frames, delays = motion["frames"], motion["delaysMs"]
        check([originals[i] for i in frames] == [actor["sourceFrames"][i] for i in actor["clips"][name]]
              and len(delays) == len(frames)
              and all(type(ms) is int and ms > 0 for ms in delays)
              and all(0 <= i < len(actor["sourceFrames"]) for i in frames), name)
    check(sum(table["motions"]["slash"]["delaysMs"]) == 360, "slash 재생 시간")


def verify_paradox(f):
    path = "Resource/Paradox/stages.json"
    header = "Server/Private/ParadoxBalance.h"
    original = (f.root / path).read_bytes()
    table = f.read(path)
    campaign, stages = table["campaign"], table["stages"]
    check(campaign["pageCount"] * len(stages) == 250 and
          (campaign["firstLayout"], campaign["repeatLayout"]) == (1, 2), "미궁 구역 수")
    check([s["title"] for s in stages] == ["흐릿한 경계", "멈춘 광장", "유리 무덤", "침묵의 극장", "미련의 전당"]
          and stages[2]["bosses"][1]["atHpPercent"] == 80, "미궁 층과 교대 조건")
    for page in table["pages"]:
        check(len(page["rows"]) == len(stages) and
              all(math.isfinite(r["x"][r["main"]]) for r in page["rows"]), "미궁 지도 좌표")
    cli(f, "paradox")
    visual = edit(table, "stages.0.title", "화면 전용 제목")
    visual["pages"][0]["rows"][0]["y"] += 1
    f.write(path, visual)
    cli(f, "paradox")
    f.write(path, edit(table, "stages.0.hpPercent", 135))
    cli(f, "paradox", reject="서버 재빌드")
    cli(f, "paradox", "--write")
    check("PARADOX_FLOOR_HP[] = {135," in (f.root / header).read_text("utf8"), "미궁 HP 배율")
    expected = f.sha(header)
    for key, value in [
        ("campaign.pageCount", 51), ("campaign.repeatLayout", 3), ("pages.1.rows.4", DELETE),
        ("stages.4", DELETE), ("stages.1.floor", 1), ("stages.2.category", "side"),
        ("stages.2.bosses.1", DELETE), ("stages.2.bosses.1.atHpPercent", 100),
        ("stages.3.bosses.0.actor", "../other"), ("stages.4.bosses.0.displayName", " "),
        ("stages.0.hpPercent", 501), ("campaign.growthPercentPerPage.hp", 0),
        ("campaign.growthPercentPerPage.attack", 1.5), ("campaign.growthPercentPerPage.gold", 101),
    ]:
        f.write(path, edit(table, key, value))
        cli(f, "paradox", "--write", reject=".")
        check(f.sha(header) == expected, key)
    (f.root / path).write_bytes(original)
    cli(f, "paradox", "--write")
    cli(f, "paradox")
    cli(f, "venus")
    cli(f, "venus", "--write")
    cli(f, "venus")


def verify_publisher(f, game):
    current = f.state()
    blocked = [r[:5] + "#" + r[6:] for r in game["maps"]["reef"]["rows"]]
    rewards = game["bossRewards"]["venus"]
    cases = [
        ("maps.reef.rows", blocked, "reef.*spawn"),
        ("classes.1.skills.0.cooldown", 0, "skills"),
        ("tree.surge.skill.range", -1, "tree.surge"),
        ("extraSkills.7.cooldown", 0, "extraSkills.g"),
        ("classes.1.skills.12.effectId", DELETE, "skills.*asset"),
        ("classes.2.skills.14.effectId", "boss.impact", "플레이어 효과"),
        ("classes.0.additionalSkills.0.iconId", "not-installed", "아이콘"),
        ("skillEffects.w.asset", "../Item/lens", "스킬 이펙트 w 자산"),
        ("skillEffects.w.size", .24, "스킬 이펙트 w 크기"),
        ("skillEffects.g.opacity", 1.1, "스킬 이펙트 g 불투명도"),
        ("skillEffects.e", DELETE, "스킬 이펙트 목록"),
        ("skillEffects.a.damage", 2000, "스킬 이펙트 a"),
        ("ui.raid", game["ui"]["dungeon"], "겹침"),
        ("ui.inventory", game["ui"]["shop"], "겹침"),
        ("ui.inventory.w", 11, "버튼 영역"),
        ("items.0.name", "   ", "이름"),
        ("enhancement.0.chance", 10001, "enhancement"),
        ("enhancement.0.cost", 0, "enhancement"),
        ("enhancement.1.power", 0, "enhancement"),
        ("bossRewards.michaela.0.item", "potion", "bossRewards"),
        ("bossRewards.venus.0.weight", 0, "bossRewards"),
        ("bossRewards.venus", rewards + rewards[:1], "bossRewards"),
        ("bossRewards.venus", rewards[:1], "직업별 무기"),
        ("market", DELETE, "market.maxPrice"),
        ("market.feePercent", -1, "market.feePercent"),
        ("market.listingLimit", 101, "market.listingLimit"),
        ("market.tradeTimeoutTicks", 0, "market.tradeTimeoutTicks"),
        ("chat", DELETE, "chat.maxCharacters"),
        ("chat.maxCharacters", 97, "chat.maxCharacters"),
        ("chat.cooldownTicks", -1, "chat.cooldownTicks"),
        ("chat.historyLimit", 201, "chat.historyLimit"),
        ("chat.theme", "../other", "chat.theme"),
        ("patterns.0.id", DELETE, "패턴"),
        ("patterns.0.at", game["period"] - 1, "주기"),
    ]
    cases.extend(("ui.shop.image", image, "UI 이미지")
                 for image in ("../Effect/w.png", "UI/missing.png", "Effect/Atlas/w.png"))
    cases.extend(("patterns.0.telegraphEffect", effect, "보스 효과") for effect in ("w", "boss.notfound"))

    def compare(candidate, expected=None, reject=None):
        f.write("candidate.json", candidate)
        if expected is not None:
            f.write("expected.json", expected)
        cli(f, "compare", "candidate.json", "expected.json" if expected is not None else "candidate.json",
            reject=reject)

    compare(game)
    for field, value, reason in cases:
        compare(edit(game, field, value), reject=reason)
        check(f.state() == current, field)
    compare(edit(game, "ui.raid", game["ui"]["inventory"]))
    old = edit(game, "skillEffects", DELETE)
    defaults = {s["id"]: dict(asset=s["id"], size=1, opacity=1) for s in game["extraSkills"]}
    compare(old, dict(old, skillEffects=defaults))
    old = edit(game, "ui.shop.image", "UI/slot.png")
    old["patterns"][0]["impactEffect"] = "boss.warning"
    compare(old, edit(old, "ui.shop.image", "UI/Shop/slot.png"))
    old, defaults = deepcopy(game), deepcopy(game)
    for row, expected in zip(old["patterns"], defaults["patterns"]):
        row.pop("telegraphEffect", None)
        row.pop("impactEffect", None)
        expected.update(telegraphEffect="boss.warning", impactEffect="boss.impact")
    compare(old, defaults)

    # 실행본과 원본의 해시가 모두 일치해야 압축 텍스처를 채택할 수 있다.
    file = f.root / "Data/effectCatalog.json"
    original = file.read_bytes()
    clips = f.read(file)
    neo = by_id(clips["effects"], "neo")
    neo["bc7"]["sourceSha256"] = "0" * 64
    f.write(file, clips)
    compare(game, reject="BC7 원본")
    file.write_bytes(original)
    dds = f.root / "Resource" / neo["bc7"]["atlas"]
    content = dds.read_bytes()
    dds.write_bytes(content[:-1] + bytes([content[-1] ^ 1]))
    compare(game, reject="BC7 파일")
    dds.write_bytes(content)
    f.write(file, edit(f.read(file), "effects.0.frames.0.rect.2", 999999))
    compare(game, reject="프레임 경계")
    file.write_bytes(original)
    image = f.root / "Resource/Effect/e.png"
    content = image.read_bytes()
    image.unlink()
    other = deepcopy(game)
    for value in other["skillEffects"].values():
        value["asset"] = "g"
    compare(other, reject="스킬 이펙트 e PNG 누락")
    image.write_bytes(content)

    editor = f.read(GAME)
    editor["skillEffects"]["w"] = dict(asset="g", size=1.5, opacity=.4)
    editor["skillEffects"]["e"]["opacity"] = 0
    f.write("candidate-game.json", editor)
    f.write("candidate-actions.json", f.read(ACTIONS))
    f.save(current)
    saved = f.state()
    f.publish(current, reject="변경")
    check(saved["runtimeGame"] == current["runtimeGame"] and f.state() == saved, "게시 전 해시")
    # 매니페스트를 만들지 못하면 기존 실행본과 게시 기록을 그대로 둔다.
    stub = f.root / "Bin/Chat.exe"
    content = stub.read_bytes()
    stub.unlink()
    before = f.product()
    f.publish(saved, reject="Chat.exe")
    check(before == f.product() and f.state() == saved, "게시 실패 후 실행본 보존")
    stub.write_bytes(content)
    f.publish(saved)
    published = f.read(RUNTIME)
    check(published["skillEffects"] == editor["skillEffects"], "스킬 이펙트 저장과 게시")
    # 타격표는 기존 실행본이 아니라 현재 동작 문서에서 다시 구워진다.
    check(published == dict(editor, playerHits=expected_hits(f.read(ACTIONS))), "스킬 이펙트 편집 후 다른 키 변경")
    backups = list((f.root / "Data/Backups").glob("*/changes.json"))
    check(len(backups) == 1, "백업 개수")
    entry = next(r for r in f.read(backups[0])["entries"] if r["file"] == RUNTIME)
    check(f.sha(backups[0].parent / entry["name"]) == entry["before"] == saved["runtimeGame"]
          and entry["after"] == f.sha(RUNTIME), "교체 전 실행본 바이트와 백업 기록")
    manifest = {r["path"]: r["sha256"] for r in f.read("Manifest.json")["files"]}
    for path in ("Bin/Server.exe", "Resource/Effect/g.png", RUNTIME, "Data/winterActors.json"):
        check(manifest[path] == f.sha(path), path)
    check(not list((f.root / "Data").glob("*.tmp")), "게시 임시 파일")
    cli(f, "verify")


def png(f, path, size=None):
    relative = PurePosixPath(path)
    check(path.endswith(".png") and not relative.is_absolute() and ".." not in relative.parts
          and not re.search(r"[\\:]", path) and str(relative) == path, path)
    data = (f.root / "Resource" / path).read_bytes()
    check(data[:8] == b"\x89PNG\r\n\x1a\n" and data[12:16] == b"IHDR" and data[-8:-4] == b"IEND", path)
    dims = list(struct.unpack_from(">II", data, 16))
    check(min(dims) > 0 and (size is None or size == dims), f"{path} {dims} / {size}")
    return dims


def sheet(f, path, size, frames):
    png(f, path, size)
    check(frames, path)
    for i, frame in enumerate(frames):
        # 뒤 두 값은 발 기준 오프셋이어서 음수가 될 수 있다.
        x, y, w, h, left, top = frame
        check(all(type(n) is int and -(2**31) <= n < 2**31 for n in frame)
              and min(x, y) >= 0 and min(w, h) > 0 and x+w <= size[0] and y+h <= size[1], f"{path} #{i}")


def verify_rewards(f, game, motions):
    weapons = f.read("Data/weaponLooks.json")["weapons"]
    items = {i["id"]: i for i in game["items"]}
    classes = game["classes"]
    for grade, ids in [("레전더리", ["jade_anchor", "legend_beam", "legend_katana"]),
                       ("에픽", ["tide_anchor", "epic_beam", "epic_katana"])]:
        check(len(classes) == len(ids), grade)
        for job, key in enumerate(ids):
            item = items[key]
            check(item["kind"] == "weapon" and item["name"] and item["job"] == job, key)
            if item.get("sourceItem"):
                check(item["sourceItem"]["rarity"] == grade, key)
            png(f, f"Item/{key}.png", [48, 48])
            check(weapons[key]["part"] in motions[classes[job]["id"]]["layers"], key)
    for key in ("venus_silk", "venus_epic_box", "paradox_legend_box"):
        check(key not in items and all(row["item"] != key for row in game["bossRewards"]["venus"]), key)
        png(f, f"Item/{key}.png", [48, 48])
    sources = f.read("Assets/무기_상자_출처.json")
    hashes = set()
    for path in ("Item/venus_epic_box.png", "Item/paradox_legend_box.png", "UI/Venus/RewardBook.png"):
        png(f, path, [48, 48])
        sha = f.sha("Resource/" + path)
        check(sha == sources[path]["sha256"], path)
        hashes.add(sha)
    check(len(hashes) == 3, "서로 다른 상자, 보상 아이콘")
    png(f, "UI/Inventory/DragonEquipment.png", [462, 42])
    styles = [key for key, item in items.items() if item.get("kind") == "hair"]
    check(len(styles) == 8, "머리 아바타 수")
    for key in styles:
        png(f, f"Item/{key}.png", [48, 48])
        for pose in range(4):
            png(f, f"Appearance/{key}{pose}.png", [165, 165])
        check(key in motions[classes[0]["id"]]["layers"], key)


def rect(row, key):
    check(len(row) == 4 and all(map(math.isfinite, row)) and min(row[2:]) > 0, key)


def verify_ui(f, game):
    lobby = f.read("Data/lobby.json")
    layout, images, servers = lobby["layout"], lobby["images"], lobby["servers"]
    check(lobby["version"] == 1 and lobby["referenceSize"] == [1920, 1080], "로비 기준 크기")
    for field in "panel title columns connect footnote firstRow typeCell nameCell countCell".split():
        rect(layout[field], field)
    check(min(layout["rowPitch"], lobby["timeline"]["fadeInMs"], lobby["timeline"]["fadeOutMs"]) > 0, "로비")
    for key in "loading background panel title columns connect selected spark hover type".split():
        check(images["lobby." + key], key)
    for path in images.values():
        check(path.startswith("UI/Lobby/"), path)
        png(f, path)
    check(len(servers) == len({s["id"] for s in servers}) == 8, "서버 ID 중복 또는 누락")
    x, y, w, h = layout["firstRow"]
    scale = 1280 / lobby["referenceSize"][0]
    for i, server in enumerate(servers):
        top = (y + i * layout["rowPitch"]) * scale
        check(isinstance(server["id"], str) and server["id"] and images[server["nameImage"]]
              and x >= 0 and (x+w)*scale <= 1280 and top >= 0 and top+h*scale <= 720, server)
    for key, name in dict(inventory="bag", armory="armory", shop="sera").items():
        button = game["ui"][key]
        rect([button[k] for k in "xywh"], key)
        png(f, f"UI/HUD/{name}.png")
        if button.get("image"):
            path = re.sub("^hud[./]", "UI/HUD/", button["image"])
            if path.startswith("UI/HUD/") and not path.endswith(".png"):
                path += ".png"
            check(path.startswith("UI/"), path)
            png(f, path)
    table = f.read("Data/uiImages.json")
    check(table, "창 이미지 목록")
    for key, path in table.items():
        check(key and path.startswith("UI/"), path)
        png(f, path)


def verify_motion_format(f, motions):
    text = (f.root / "Data/actorMotions.json").read_text("utf8")
    lines = text.splitlines()
    check(text.endswith("\n") and all(len(line) <= 110 for line in lines), "동작표 줄 길이")

    def indices(body, expected):
        rows = body.strip().splitlines()
        check(len(rows) == math.ceil(len(expected)/16) and (len(expected) > 16 or "\n" not in body), "자세 줄 수")
        for i, line in enumerate(rows):
            check(json.loads("[" + line.rstrip().rstrip(",") + "]") == expected[i*16:i*16+16], line)

    sources = re.findall(r'"sourceFrames": *\[([^\]]*)\]', text)
    blocks = re.findall(r'"clips": *\{([^{}]*)\}', text)
    check(len(sources) == len(blocks) == len(motions), "동작표 항목 수")
    expected = []
    for source, block, actor in zip(sources, blocks, motions.values()):
        indices(source, actor["sourceFrames"])
        clips = re.findall(r'"([^"]+)": *\[([^\]]*)\]', block)
        check([key for key, _ in clips] == list(actor["clips"]), "동작표 클립 순서")
        for key, body in clips:
            indices(body, actor["clips"][key])
        for layer in actor["layers"].values():
            expected.extend(layer["frames"])
        for changes in actor.get("transforms", {}).values():
            expected.extend(changes)
    check([json.loads(line.rstrip(",")) for line in lines if line.lstrip().startswith("[")] == expected,
          "자세와 이동 보정 한 행씩 저장")


def verify_motions(f, game, motions):
    verify_motion_format(f, motions)
    classes = {job["id"]: job for job in game["classes"]}
    check(list(classes) == ["pilot", "diver", "keeper"], "직업 순서")
    check(set(motions) == set(classes) | set(game["monsters"]), "배우 목록")
    for actor, row in motions.items():
        source, clips, slots = row["sourceFrames"], row["clips"], row["slots"]
        rect(row["bounds"], actor)
        check(all(type(n) is int for n in row["bounds"]), actor)
        check(source and all(type(n) is int and 0 <= n <= 0xffffffff for n in source), actor)
        for key, clip in clips.items():
            check(clip and all(type(n) is int and 0 <= n < len(source) for n in clip), key)
        for key, changes in row.get("transforms", {}).items():
            travel = actor == "pilot" or (actor == "diver" and key in (
                "practiceChargeCrash", "practiceFlashCut", "practiceTripleSlash"))
            check(changes[0][0] == 0, key)
            last = -1
            for move in changes:
                step = move[0]
                check(len(move) == (6 if travel else 5) and type(step) is int and last < step < len(clips[key])
                      and all(map(math.isfinite, move[1:4])) and type(move[4]) is bool
                      and (not travel or 0 <= move[5] <= 1), key)
                last = step
        if actor in classes:
            job = classes[actor]
            check(job["name"] and job["advancement"] and clips["walk"], actor)
            skills = list(job["skills"])
            if actor == "pilot":
                skills += game["extraSkills"] + [game["neoAwakening"]] + job["additionalSkills"]
            check(len(skills) == len(slots) == 15 and all(s["name"] for s in skills)
                  and all(key in clips for key in slots), actor)
        else:
            check(slots == [], actor)
        for key, layer in row["layers"].items():
            check(re.fullmatch("[a-zA-Z0-9_-]+", key) and len(layer["frames"]) == len(source), key)
            sheet(f, f"Actor/Motion/{actor}/{key}.png", layer["sheet"], layer["frames"])

    for actor, expected in [
        ("crab", ([0], range(11, 17), range(1, 5))),
        ("wisp", ([0], range(11, 17), range(19, 24))),
        ("warden", (range(23, 31), range(31, 39), range(63, 73))),
    ]:
        row = motions[actor]
        for key, frames in zip(("idle", "walk", "attack"), expected):
            check([row["sourceFrames"][i] for i in row["clips"][key]] == list(frames), actor + " " + key)


def verify_equipment(f, game, motions):
    table = f.read("Data/weaponLooks.json")
    weapons = table["weapons"]
    icons = f.read("Assets/무기_출처.json")
    items = {i["id"]: i for i in game["items"]}
    equipment = [i for i in items.values() if i.get("kind") == "weapon"]
    hair = {i["id"] for i in items.values() if i.get("kind") == "hair"}
    check(table["version"] == 1 and set(weapons) == {i["id"] for i in equipment}, "무기 목록")
    check(len(items) == len(game["items"]) and len(game["enhancement"]) == 10, "아이템 ID와 강화 단계")
    check([sum(i["job"] == j for i in equipment) for j in range(3)] == [6, 4, 4], "직업별 무기 수")
    check(hair == {style + "_" + color for style in ("pony", "layer") for color in "abcd"}, "세라샵 머리")
    for key in hair:
        item = items[key]
        check((item["shop"], item["currency"], item["power"]) == ("avatar", "sera", 0)
              and type(item["price"]) is int and item["price"] > 0, key)
    check(set(motions["pilot"]["layers"]) == {"base", "default", "anchor", "odyssey", "winter"} | hair, "브레이커")
    check("winter" not in weapons and weapons["anchor"]["part"] == "anchor"
          and weapons["odyssey"]["part"] == "odyssey" and weapons["odyssey"]["glow"] is True, "앵커 외형")
    appearance = f.read("Assets/브레이커_장비_출처.json")
    check(appearance["comparisons"]["winter"]["padding"] == 3 and
          [r["img"].split("/")[-1] for r in appearance["layers"]["winter"]] ==
          [f"ik_anchor3302{k}.img" for k in "cdegx"], "윈터 레이어")
    for key in set(motions["pilot"]["layers"]) - hair:
        size = 171 if key == "winter" else 165
        for i in range(4):
            png(f, f"Appearance/{key}{i}.png", [size, size])
    for name in ("Actor/diver.png", "Actor/keeper.png", "Effect/focus.png"):
        png(f, name)
    for item in equipment:
        key, job = item["id"], item["job"]
        check(type(job) is int and 0 <= job < len(game["classes"]), key)
        actor = game["classes"][job]["id"]
        path = f"Item/{key}.png"
        png(f, path, [48, 48])
        if key in ("anchor", "odyssey"):
            check(actor == "pilot", key)
        else:
            row = icons[path]
            check((row["id"], row["job"], row["jobId"]) == (key, job, actor), key)
        look = weapons[key]
        part, aura, glow = look["part"], look["aura"], look.get("glow", False)
        check(part in motions[actor]["layers"] and len(aura) == 4 and all(0 <= n <= 1 for n in aura)
              and type(glow) is bool, key)
        if actor == "pilot":
            check(part in ("anchor", "odyssey", "winter"), key)
        else:
            check(part in ("body", "body_starter", "body_legend") and not glow, key)
    for boss, weights in (("michaela", [60, 30, 10]), ("venus", [35, 45, 20])):
        rows = game["bossRewards"][boss]
        check(len(rows) == len({r["item"] for r in rows}), boss)
        for row in rows:
            check(row["item"] in weapons and type(row["weight"]) is int and row["weight"] > 0, row)
        for job in range(3):
            pool = [r for r in rows if items[r["item"]]["job"] == job]
            pool.sort(key=lambda r: items[r["item"]]["power"])
            total = sum(r["weight"] for r in pool)
            check([100*r["weight"]/total for r in pool] == weights, f"{boss} 직업 {job}")


SWORD_CLIPS = {
    "WeaponMaster/q": ("practiceChargeCrash", "ChargeCrash", [[0, 83], [21, 117], [32, 121], [39, 39]]),
    "WeaponMaster/w": ("meteorSword", "MeteorSword_VP2", [[0, 32], [40, 31], [58, 98], [96, 39]]),
    "WeaponMaster/e": ("practiceIllusionSlash", "IllusionSlash_VP2", [[0, 39], [14, 39], [22, 40], [51, 44], [101, 39]]),
    "WeaponMaster/r": ("practiceSwordOfMind", "SwordOfMind_VP1", [[0, 21], [12, 26], [14, 117], [16, 118], [32, 39]]),
    "WeaponMaster/t": ("practiceFlashCut", "FlashCut", [[0, 108], [13, 165], [55, 108], [61, 165], [83, 39]]),
    "WeaponMaster/y": ("invisibleSwordCut", "InvisibleSwordCut", [[0, 157], [23, 163], [29, 39]]),
    "WeaponMaster/a": ("practiceFlowMindPowerUp", "FlowMindPowerUp", [[0, 165], [48, 165], [96, 165]]),
    "WeaponMaster/s": ("practiceWeaponCombo", "WeaponCombo", [[0, 112], [27, 123], [41, 127], [52, 39]]),
    "WeaponMaster/d": ("practiceTripleSlash", "TripleSlash", [[0, 2], [27, 108], [54, 116], [81, 119], [103, 39]]),
    "WeaponMaster/f": ("practiceMomentarySlash", "MomentarySlash", [[0, 21], [23, 8], [38, 8], [64, 39]]),
    "WeaponMaster/g": ("practiceMomentarySlashEx", "MomentarySlashEx", [[0, 21], [9, 24], [29, 31], [41, 39]]),
    "GhostBlade/basic": ("speedSlashFirst", "SpeedSlash", [[0, 14], [9, 17], [12, 149], [17, 148]]),
    "GhostBlade/q": ("ghostDecollation", "GhostDecollation", [[0, 147], [12, 109], [42, 171], [75, 39]]),
    "GhostBlade/e": ("oneSlashVS", "OneSlashVS", [[0, 162], [3, 163], [10, 39]]),
    "GhostBlade/r": ("swordDanceBS", "SwordDanceBS", [[0, 17], [1, 160], [8, 162], [9, 163], [29, 39]]),
    "GhostBlade/a": ("spiritMove", "SpiritMove", [[0, 175], [47, 178], [61, 68], [62, 39]]),
    "GhostBlade/s": ("practiceSpeedSlashUpper", "SpeedSlashUpper", [[0, 14], [18, 157], [48, 174], [56, 118], [68, 121], [85, 39]]),
    "GhostBlade/d": ("ghostPierce", "GhostPierce", [[0, 176], [14, 32], [27, 38], [39, 39]]),
    "GhostBlade/f": ("practiceWhiteGhostSlash", "WhiteGhostSlash", [[0, 147], [13, 150], [27, 153], [45, 39]]),
    "GhostBlade/g": ("moonSpiritSlash", "MoonSpiritSlash", [[0, 5], [21, 9], [36, 13], [48, 39]]),
    "GhostBlade/t": ("windSpiritVS", "WindSpiritVS", [[0, 162], [2, 163], [8, 39]]),
    "GhostBlade/y": ("unlimitedSpeedSlashBVS", "UnlimitedSpeedSlashBVS", [[0, 175], [12, 8], [31, 165]]),
    "GhostBlade/h": ("hellSlash", "HellSlash_VP2", [[0, 164], [47, 174], [55, 39]]),
}


def verify_skills(f, game, motions):
    actions = f.read("Data/actionSequences.json")["actions"]
    effects = f.read("Data/effectCatalog.json")["effects"]
    for job in game["classes"][1:]:
        actor = job["id"]
        for i, skill in enumerate(job["skills"]):
            key = skill["effectId"]
            action, effect = by_id(actions, key), by_id(effects, key)
            png(f, f"Skill/{skill['iconId']}.png")
            png(f, effect["atlas"])
            check(action["owner"] == effect["owner"] == "character/" + actor, key)
            # 전용 시연이 있는 기술은 슬롯의 공통 동작 대신 시퀀서가 고른 클립을 쓴다.
            folder = "WeaponMaster" if actor == "diver" else "GhostBlade"
            name = folder + "/" + key.split(".")[-1]
            clip = SWORD_CLIPS[name][0] if name in SWORD_CLIPS else motions[actor]["slots"][i]
            check(motions[actor]["clips"][clip], clip)
            tracks = {(r["kind"], r.get("asset")) for r in action["tracks"]}
            check(("actor", f"motion/field/{actor}/{clip}") in tracks and ("effect", key) in tracks, key)
    for job in ("Breaker", "WeaponMaster", "GhostBlade"):
        prefix = job.lower() + ".practice"
        book = f.read(f"Resource/SkillAudio/{prefix}.json")
        keys = list("qwertyasdfg") + ["ctrl"] + (["alt"] if job == "Breaker" else [])
        check(book["tickRate"] == 20 and len(book["actions"]) == len(keys), job)
        for key in keys:
            action = by_id(book["actions"], prefix + "." + key)
            effect = f.read(f"Resource/Effect/{job}/{'Neo' if key == 'alt' else key}.json")
            check(action["events"] and action["replay"] == effect["source"]
                  and action["replaySHA256"] == effect["sha256"], action["id"])
            for field in ("beginMs", "endMs"):
                check(action.get("source" + field[0].upper() + field[1:], action[field]) == effect[field], field)
            duration = action["ticks"]*50
            length = effect["endMs"] - effect["beginMs"]
            check(action["endMs"] - action["beginMs"] == duration, action["id"])
            if key in ("ctrl", "alt"):
                check(action["ticks"] == math.floor(length/50 + .5), key)
            cues = set()
            for cue in action["events"]:
                name, start = cue["file"], cue["startMs"]
                if key in ("ctrl", "alt"):
                    expected = max(0, cue["sourceClock"] - effect["beginMs"]) * duration / length
                    check(abs(start - expected) < .0001, name)
                check((name, start) not in cues and 0 <= start < duration
                      and re.fullmatch(r"[a-z0-9_]+\.wav", name), name)
                cues.add((name, start))
                audio = (f.root / "Resource/SkillAudio" / name).read_bytes()
                check(audio[8:12] == b"WAVE" and (not cue.get("sha256") or cue["sha256"] == digest(audio)), name)


def verify_replays(f, game, motions):
    def frames(actor, clip):
        return [actor["sourceFrames"][i] for i in actor["clips"][clip]]

    def poses(seq):
        return [pose for i, pose in enumerate(seq) if not i or pose != seq[i-1]]

    def offset(actor, clip, i):
        return next(row[1:] for row in reversed(actor["transforms"][clip]) if row[0] <= i)

    pilot, diver, keeper = (motions[key] for key in ("pilot", "diver", "keeper"))
    check([len(set(a["sourceFrames"])) for a in (pilot, diver, keeper)] == [115, 84, 90], "배우 원본 자세 수")
    for file, (clip, replay, samples) in SWORD_CLIPS.items():
        actor = diver if file.startswith("WeaponMaster") else keeper
        data = f.read(f"Resource/Effect/{file}.json")
        seq = frames(actor, clip)
        check(data["source"] == f"SkillReplay/Swordman/{replay}.rep"
              and len(seq) == math.floor((data["endMs"] - data["beginMs"])*.06 + .5)
              and all(seq[i] == pose for i, pose in samples), clip)
    for key, replay, samples in [
        ["q", "UnBoundTempest", [10, 122, 31, 103, 4]],
        ["w", "HullBreach", [4, 137, 142, 6, 9]],
        ["e", "PierceImpact_VP1", [5, 87, 88, 4, 6]],
        ["r", "WaveBreaker_VP1", [97, 121, 127, 6, 9]],
        ["t", "Maelstrom", [6, 91, 120, 5, 8]],
        ["y", "TideBound", [46, 139, 52, 6, 12]],
        ["a", "RiptideUprising", [97, 120, 108, 6, 4]],
        ["s", "Tidepiercer", [4, 82, 80, 4, 5]],
        ["d", "SeaDragonTooth", [38, 138, 138, 141, 7]],
        ["f", "GaleSlash", [4, 114, 4, 7, 4]],
        ["g", "DreadfallBarrage_VP2", [128, 137, 142, 5, 9]],
        ["h", "DeepWaterCall", [7, 8, 4, 8, 9]]
    ]:
        data = f.read(f"Resource/Effect/Breaker/{key}.json")
        clip = "practice" + key.upper()
        seq = frames(pilot, clip)
        check(data["source"] == f"SkillReplay/ImperialKnight/{replay}.rep"
              and len(seq) == math.floor((data["endMs"] - data["beginMs"])*.06 + .5)
              and [seq[len(seq)*i//4] for i in range(4)] + [seq[-1]] == samples, clip)
        travel = dict(q=1, w=.82278, y=1, d=1, g=.85377)
        check(max(r[5] for r in pilot["transforms"][clip]) == travel.get(key, 0), clip)
    for job, clip, step, expected in [
        ("pilot", "practiceW", 23, [40.214, -141.349, -.523599, False, .53797]),
        ("pilot", "practiceG", 31, [6.371, -13.83, .174533, True, .05425]),
        ("pilot", "practiceG", 33, [68.499, -70.641, 5.235988, False, .19575]),
        ("pilot", "practiceG", 80, [14.795, 8.376, .025249, False, .85377]),
        ("keeper", "speedSlashFirst", 9, [-4, 0, 0, False]),
        ("keeper", "practiceSpeedSlashUpper", 11, [-3.72, 1.03, -.034907, False]),
        ("keeper", "practiceSpeedSlashUpper", 68, [17, 0, 0, False]),
        ("keeper", "practiceWhiteGhostSlash", 13, [-59, 0, 0, False]),
        ("keeper", "swordDanceBS", 0, [-68, 7, 0, False]),
        ("keeper", "swordDanceBS", 9, [-83, 0, 0, False]),
        ("keeper", "swordDanceBS", 29, [0, 0, 0, False]),
        ("diver", "practiceChargeCrash", 11, [-70, 0, 0, False, .52326]),
        ("diver", "practiceTripleSlash", 27, [-6, 0, 0, True, .2597]),
        ("diver", "practiceTripleSlash", 54, [12, 0, 0, False, .46866]),
        ("diver", "practiceTripleSlash", 81, [-23, 0, 0, True, .85373]),
        ("diver", "practiceWeaponCombo", 27, [41, 0, 0, False]),
    ]:
        check(offset(motions[job], clip, step) == expected, f"{clip} #{step}")
    sea = f.read("Resource/Effect/Breaker/ctrl.json")
    check(len(pilot["clips"]["practiceCtrl"]) == math.floor((sea["endMs"]-sea["beginMs"])/50+.5)*3
          and sea["source"] == "SkillReplay/ImperialKnight/SeaBane.rep"
          and any(c.get("canvas") and c["img"] == "cutin/imperialknight_breaker2nd" for c in sea["cells"])
          and any(not c.get("canvas") and c["img"] == "seabane/finalwatersplash" for c in sea["cells"]), "SeaBane")
    check(poses(frames(pilot, "practiceD"))[6:24] ==
          [113, 138, 62, 113, 138, 139, 140, 141, 142, 113, 64, 62, 113, 137, 62, 113, 62, 138], "D 회전")
    dragon = f.read("Resource/Effect/Breaker/d.json")
    for ms, layer, present in [(2057, "dragonhead", False), (2103, "dragonhead", True),
                               (2267, "dragonhead", True), (2284, "dragonbody", True), (2303, "dragonhead", False)]:
        draws = next(r["draws"] for r in reversed(dragon["samples"]) if r["ms"] <= ms)
        check(any(dragon["cells"][r[0]]["img"] == "seadragontooth/" + layer for r in draws) == present, ms)
    check(len(pilot["clips"]["practiceG"]) == 135
          and pilot["clips"]["practiceW"][23] == pilot["clips"]["practiceG"][33], "브레이커 W와 G")
    check(poses(frames(keeper, "practiceSpeedSlashUpper")[:18]) == poses(frames(keeper, "speedSlashFirst"))
          and frames(keeper, "practiceSpeedSlashUpper")[12] == 18, "검귀 S 첫 검격")
    transforms, clips = diver["transforms"], diver["clips"]
    check(transforms["practiceIllusionSlash"] == [[0, 0, 0, 0, False]]
          and transforms["practiceSwordOfMind"] == [[0, 0, 3, 0, False], [32, 0, 0, 0, False]]
          and set(clips["practiceIllusionSlash"]).issubset(clips["idle"])
          and not ({"meteorSword", "invisibleSwordCut"} & set(transforms))
          and clips["practiceChargeCrash"][0] == clips["practiceChargeCrash"][11]
          and offset(diver, "practiceWeaponCombo", 54)[0] < 3, "웨펀마스터 이동 보정")
    for name in ("practiceChargeCrash", "practiceFlashCut", "practiceTripleSlash"):
        check(offset(diver, name, 0)[4] == 0 and any(r[5] == 1 for r in transforms[name])
              and offset(diver, name, len(clips[name])-1)[4] < .05, name)


def verify_stages(f, game):
    def check_clips(folder, names):
        clips = f.read("Resource/" + folder + "/clips.json")
        for key in names:
            row = clips[key]
            file = f"{folder}/{key}.png"
            check(row["sheet"] == file and 0 < row["fps"] <= 120 and len(row["frames"]) <= 4096, file)
            sheet(f, file, row["size"], row["frames"])

    actors = []
    for stage in f.read("Resource/Paradox/stages.json")["stages"]:
        for boss in stage["bosses"]:
            png(f, "Paradox/" + boss["portrait"], [24, 24])
            if boss.get("actor"):
                actors.append(boss["actor"])
                check_clips("Paradox/Actors/" + boss["actor"], ("idle", "walk", "attack"))
    check(actors == ["florian", "disso_nantia", "nantia", "pius", "vagus"], "미궁 보스 순서")

    table = f.read("Data/venusStages.json")
    gates = table["gates"]
    check(table["version"] == 1 and table["lobby"]["background"] == "venus-lobby", "베누스 대기실")
    for name in ("Map/venus-lobby.png", "Actor/VenusGuide.png", "Raid/venus/mirror.png"):
        png(f, name)
    check([g["gate"] for g in gates] == [1, 2, 3] and
          [g["background"] for g in gates] == ["venus-hall", "venus-hall", "venus-chapel"]
          and gates[0]["prison"]["background"] == "venus-prison"
          and gates[2]["plaza"]["background"] == "venus-plaza", "베누스 관문 배경")
    stages = f.read("Assets/베누스_출처.json")
    for key, size in dict(hall=[1568, 840], chapel=[1568, 960], plaza=[2016, 840], prison=[568, 386],
                          glass=[1845, 724], actors=[2048, 2048], entry=[3840, 2160]).items():
        path = f"Map/venus-{key}.png"
        png(f, path, size)
        check(stages[path]["size"] == size and stages[path]["images"], path)
    check([g["phaseFolders"] for g in gates] == [["sereina"], ["ludis"], ["venus", "venus2", "venus3", "venus4"]]
          and [g["hud"]["maxLines"] for g in gates] == [2500, 2500, 6325]
          and gates[2]["hud"]["faces"]["venus2"]["title"] == "황금의 광채 베누스", "베누스 단계")
    portraits = dict(sereina=2488, ludis=2490, venus=2491, venus2=2492, venus3=2493, venus4=2495)
    sources = f.read("Assets/레이드_HUD_출처.json")
    for gate in gates:
        folders, hud = gate["phaseFolders"], gate["hud"]
        check(gate["title"].strip() and math.isfinite(gate["scale"]) and gate["scale"] > 0
              and gate["portrait"] == f"Raid/{folders[0]}/portrait.png"
              and hud["level"] == 145 and list(hud["faces"]) == folders, gate["title"])
        png(f, gate["portrait"])
        png(f, f"Raid/{folders[0]}/cutin.png")
        for folder, face in hud["faces"].items():
            key = f"Raid/Hud/{folder}.png"
            png(f, key, [24, 24])
            check(face["title"].strip() and sources[key]["img"] == "sprite/monster/monsterface.img"
                  and sources[key]["frame"] == portraits[folder], key)
            check_clips("Raid/" + folder, ("idle", "attack", "effect"))
    paths = set()
    for row in game["venusPatterns"]:
        gate = gates[row["gate"]-1]
        folder = gate["phaseFolders"][row["phase"]-1]
        check(row["boss"] == gate["hud"]["faces"][folder]["title"], folder)
        for suffix in ("-ready", ""):
            path = f"Raid/{folder}/fx-{row['id']}{suffix}.png"
            png(f, path, [1024, 1024])
            paths.add(path)
    check(len(game["venusPatterns"]) == 12 and len(paths) == 24, "베누스 단계별 전조와 타격")


def verify_weapon_layers(f, game, motions):
    idle = {r["file"]: r for r in f.read("Assets/선별_출처.json")}
    sources = f.read("Assets/배우_액션_출처.json")
    weapons = f.read("Data/weaponLooks.json")["weapons"]
    anchors = [weapons[key] for key in ("anchor", "jade_anchor", "tide_anchor")]
    check([r["part"] for r in anchors] == ["anchor", "odyssey", "winter"]
          and [r.get("glow", False) for r in anchors] == [False, False, True], "등급별 앵커")
    for part in motions["pilot"]["layers"]:
        path = f"Actor/Motion/pilot/{part}.png"
        check(sources[path]["sha256"] == f.sha("Resource/" + path), part)

    def outfit(record):
        return [r for r in record["sources"] if "/weapon/" not in r["img"]]

    for actor, ids, size, foot, models, sides, coat, hair in [
        ("diver", ["blue_beam", "legend_beam", "epic_beam"], 131, [67, 130],
         [("beamswd0000", 7), ("beamswd0700", 2), ("beamswd0000", 1)],
         ["b1", "b2", "c1", "c2"], "sm_coat14300a.img", "sm_hair12800a.img"),
        ("keeper", ["steel_katana", "legend_katana", "epic_katana"], 129, [64, 128],
         [("katana0000", 0), ("katana1000", 0), ("katana0000", 2)],
         ["b", "c"], "sm_coat22000a.img", "sm_hair19700a.img"),
    ]:
        parts = [weapons[key]["part"] for key in ids]
        check(parts == ["body_starter", "body_legend", "body"], actor)
        files = [f"Actor/Motion/{actor}/{part}.png" for part in parts]
        check(len({f.sha("Resource/" + file) for file in files}) == 3, actor)
        for i, file in enumerate(files):
            record = sources[file]
            check(record["sha256"] == f.sha("Resource/" + file)
                  and outfit(record) == outfit(sources[files[2]]), file)
            model, palette = models[i]
            layers = [r for r in record["sources"] if "/weapon/" in r["img"]]
            check([r["img"].split("/")[-1] for r in layers] == [model + side + ".img" for side in sides]
                  and all(r.get("palette", 0) == palette for r in layers), file)
            if i == 2:
                continue
            check(len(record["idle"]) == 4, file)
            for j, frame in enumerate(record["idle"]):
                suffix = f"_{j}" if j else ""
                path = f"Actor/{actor}{parts[i][4:]}{suffix}.png"
                check(frame["file"] == path and frame["sha256"] == f.sha("Resource/" + path)
                      and frame["frame"] == 94 + j and [235-frame["crop"][0], 340-frame["crop"][1]] == foot, path)
                png(f, path, [size, size])

        body = sources[files[2]]
        names = [r["img"].split("/")[-1] for r in body["sources"]]
        model = models[2][0]
        check(names.index(model+sides[0]+".img") < names.index(coat) < names.index(model+sides[len(sides)//2]+".img")
              and hair in names, actor)
        left, top, right, bottom = body["bounds"]
        motion = motions[actor]
        check(motion["bounds"] == [left-235, top-340, right-left, bottom-top], actor)
        for _, _, w, h, dx, dy in motion["layers"]["body"]["frames"]:
            check(left <= 235+dx <= right-w and top <= 340+dy <= bottom-h, actor)
        for key, expected in (("idle", range(39, 45)), ("walk", range(51, 59)), ("townWalk", range(98, 106))):
            check([motion["sourceFrames"][i] for i in motion["clips"][key]] == list(expected), actor)
        parts = [{k: r[k] for k in ("img", "crc32", "palette")}
                 for r in body["sources"] if "/weapon/" in r["img"]]
        check(all(re.fullmatch("[a-fA-F0-9]{8}", r["crc32"]) for r in parts), actor)
        if actor == "diver":
            for j in range(4):
                suffix = (f"_{j}" if j else "") + ".png"
                path = "Actor/diver" + suffix
                gear = idle["Resource/" + path]["equipment"]
                check(gear["parts"] == parts and gear["frame"] == 94+j
                      and gear["sourceFoot"] == [235, 340] and gear["foot"] == foot, path)
                png(f, path, [131, 131])
                png(f, "Actor/keeper_idle" + suffix, [129, 129])
                png(f, "Actor/keeper" + suffix, [197, 197])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path, default=ROOT / "Bin/Cook.exe")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="dnf-data-test-") as folder:
        f = Fixture(Path(folder), args.executable.resolve(strict=True))
        for path in ("Server/Private/ParadoxBalance.h", "Server/Private/VenusGems.h", "Client/Private/VenusPatterns.h"):
            (f.root / path).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / path, f.root / path)
        game, motions = f.read(RUNTIME), f.read("Data/actorMotions.json")
        verify_raids(f, game, motions)
        verify_paradox(f)
        verify_publisher(f, game)
        verify_ui(f, game)
        verify_motions(f, game, motions)
        verify_rewards(f, game, motions)
        verify_equipment(f, game, motions)
        verify_weapon_layers(f, game, motions)
        verify_skills(f, game, motions)
        verify_replays(f, game, motions)
        verify_stages(f, game)
        print("Cook data OK · 패턴 6개, 게시·백업, 베누스·미궁, 장비·보상, UI·동작·효과·음원")


if __name__ == "__main__":
    main()

