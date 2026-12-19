"""등록한 게임 프로젝트의 셰이더와 저작·실행 JSON만 읽는다."""
from __future__ import annotations

import hashlib
import json
import math
import os
import re
import subprocess
from pathlib import Path
from typing import Any

HOME = Path(__file__).resolve().parent
ROOT = HOME.parents[1]
STATE = ROOT / "out/ProjectMcp"
PROJECTS = json.loads((HOME / "projects.json").read_text(encoding="utf-8"))
SOURCE = {".fx", ".hlsl", ".hlsli"}
BINARY = {".cso", ".fxo", ".dxbc"}
SPRITE = "Bin/ShaderFiles/Shader_VtxTex.cso"
Json = dict[str, Any]


def project_root(project: str) -> Path:
    if project not in PROJECTS or not re.fullmatch(r"[A-Za-z0-9_]+", project):
        raise ValueError("list_projects에서 프로젝트 이름을 확인하세요.")

    folder = ROOT.parent / project

    if not folder.is_dir() or folder.resolve() != folder or folder.is_junction():
        raise ValueError("등록된 프로젝트 폴더를 찾을 수 없습니다.")

    return folder


def local_path(root: Path, relative: str) -> Path:
    # Windows의 절대 경로, ADS, 상위 경로와 외부 폴더로 연결되는 링크를 허용하지 않는다.
    parts = relative.split("/")
    if any(p in ("", ".", "..") or p.endswith((" ", ".")) for p in parts):
        raise ValueError("목록에 표시된 상대 경로만 사용하세요.")
    if any(c in relative for c in "\\:\0*?<>|") or len(relative) > 380:
        raise ValueError("허용되지 않은 경로입니다.")

    target = root
    for part in parts:
        target = target / part
        if target.is_symlink() or target.is_junction():
            raise ValueError("링크된 파일이나 폴더는 조회할 수 없습니다.")

    if not target.resolve().is_relative_to(root):
        raise ValueError("프로젝트 밖의 경로입니다.")

    return target


def project_list() -> Json:
    result = []
    for project, config in PROJECTS.items():
        try:
            root = project_root(project)
        except ValueError:
            result.append({"project": project, "available": False})
            continue

        documents = []
        for name, relative in config["documents"].items():
            documents.append({
                "name": name,
                "path": relative,
                "available": local_path(root, relative).is_file(),
            })
        result.append({
            "project": project,
            "available": True,
            "shaderRoots": config["shaderRoots"] + config["binaryRoots"],
            "documents": documents,
        })

    return {"projects": result, "nativeProbe": (STATE / "ShaderProbe.exe").is_file()}


def shader_kind(relative: str) -> str:
    return "binary" if Path(relative).suffix.lower() in BINARY else "source"


def shader_files(project: str):
    root = project_root(project)
    config = PROJECTS[project]

    for folder in config["shaderRoots"] + config["binaryRoots"]:
        base = local_path(root, folder)
        if not base.is_dir():
            continue

        binary_only = folder in config["binaryRoots"]
        for directory, children, filenames in os.walk(base, followlinks=False):
            here = Path(directory)
            # Debug와 Release에서는 빌드 루트에 놓인 셰이더만 검색한다. 리소스 폴더까지 내려가지 않는다.
            children[:] = [] if binary_only else [
                name for name in children
                if not (here / name).is_junction() and not (here / name).is_symlink()
            ]
            for name in filenames:
                if Path(name).suffix.lower() not in (BINARY if binary_only else SOURCE | BINARY):
                    continue
                file = here / name
                if not file.is_symlink():
                    yield file.relative_to(root).as_posix()


def find_shaders(project: str, query: str, kind: str, offset: int, limit: int) -> Json:
    if not 0 <= offset or not 1 <= limit <= 50 or kind not in ("all", "source", "binary"):
        raise ValueError("offset은 0 이상, limit은 1~50, kind는 all, source, binary 중 하나입니다.")

    files = sorted(
        name for name in shader_files(project)
        if query.casefold() in name.casefold() and (kind == "all" or shader_kind(name) == kind)
    )
    return {
        "total": len(files),
        "nextOffset": offset + limit if offset + limit < len(files) else None,
        "files": [{"path": name, "kind": shader_kind(name)} for name in files[offset:offset + limit]],
    }


def load_bytes(path: Path, limit: int) -> bytes:
    if not path.is_file():
        raise ValueError("저장된 파일을 찾을 수 없습니다.")
    with path.open("rb") as source:
        data = source.read(limit + 1)

    if len(data) > limit:
        raise ValueError(f"파일이 크기 제한 {limit}바이트를 초과했습니다.")

    return data


def evidence(path: str, data: bytes) -> Json:
    return {"path": path, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def inspect_shader(project: str, path: str, pass_name: str = "") -> Json:
    root = project_root(project)
    file = local_path(root, path)
    if path not in shader_files(project):
        raise ValueError("list_shaders 결과에서 경로를 선택하세요.")

    if shader_kind(path) == "source":
        from shader_source import inspect_source

        data = load_bytes(file, 2 * 1024 * 1024)
        try:
            text = data.decode("utf-8-sig")
        except UnicodeDecodeError:
            text = data.decode("cp949")
        return {
            **evidence(path, data),
            "method": "source",
            "analysis": inspect_source(text, pass_name),
            "runtime": "소스에서 읽은 선언과 수식입니다. 실제 픽셀 출력은 측정하지 않았습니다.",
        }

    probe = STATE / "ShaderProbe.exe"
    if not probe.is_file():
        raise ValueError("ShaderProbe 빌드가 필요합니다. Tools/ProjectMcp/Setup.ps1을 확인하세요.")

    data = load_bytes(file, 32 * 1024 * 1024)
    result = subprocess.run(
        [str(probe), str(file)], cwd=STATE, stdin=subprocess.DEVNULL, capture_output=True,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=30, check=False,
    )
    if result.returncode or not result.stdout:
        raise ValueError("저장된 바이너리를 해석하지 못했습니다. DXBC 또는 FX11 파일인지 확인하세요.")
    if load_bytes(file, 32 * 1024 * 1024) != data:
        raise ValueError("조회 중 파일이 교체되었습니다. 다시 조회하세요.")

    report = json.loads(result.stdout.decode("utf-8-sig"))
    if not report.get("ok"):
        raise ValueError("네이티브 분석에 실패했습니다.")

    proof = evidence(path, data)
    if report.get("sha256", "").lower() != proof["sha256"]:
        raise ValueError("분석한 바이트와 현재 파일의 해시가 다릅니다.")

    return {**proof, "method": "compiled", **binary_summary(report, pass_name)}


def binary_summary(report: Json, pass_name: str) -> Json:
    """전체 패스 목록은 작게, 선택한 패스의 리소스는 상세하게 반환한다."""
    techniques = []
    selected = []
    for technique in report.get("techniques", []):
        passes = technique.get("passes", [])
        techniques.append({"name": technique["name"], "passes": [item["name"] for item in passes]})
        if pass_name:
            selected.extend(item for item in passes if item["name"] == pass_name)

    if pass_name and not selected:
        raise ValueError("해당 패스가 없습니다. pass_name을 비워 목록을 먼저 조회하세요.")

    stages = report.get("stages", [])
    summary = {
        "format": report.get("format"),
        "techniques": techniques,
        "stageCount": len(stages) + sum(len(p.get("stages", [])) for t in report.get("techniques", []) for p in t.get("passes", [])),
        "pixelTest": report.get("pixelTest", {"executed": False}),
    }
    sample = summary["pixelTest"]
    if pass_name and sample.get("executed") and sample.get("pass") != pass_name:
        summary["referencePixelTest"] = sample
        summary["pixelTest"] = {"executed": False, "reason": "별도 기본 패스의 표본만 측정했습니다."}
    if selected:
        summary["selectedPasses"] = selected
    elif stages:
        summary["stages"] = stages[:4]
        summary["truncated"] = len(stages) > 4

    return summary


def walk_pointer(value: Any, pointer: str) -> Any:
    if not pointer:
        return value
    if not pointer.startswith("/") or re.search(r"~(?![01])", pointer):
        raise ValueError("JSON Pointer는 /로 시작하며 ~0과 ~1 이스케이프만 지원합니다.")

    for raw in pointer[1:].split("/"):
        key = raw.replace("~1", "/").replace("~0", "~")
        if isinstance(value, dict) and key in value:
            value = value[key]
        elif isinstance(value, list) and re.fullmatch(r"0|[1-9][0-9]{0,8}", key) and int(key) < len(value):
            value = value[int(key)]
        else:
            raise ValueError("JSON 경로가 없습니다. 상위 경로의 키와 배열 크기를 확인하세요.")

    return value


def unique_object(pairs):
    data = {}
    for key, value in pairs:
        if key in data:
            raise ValueError("중복 키가 있는 JSON은 값을 단정할 수 없습니다.")
        data[key] = value
    return data


def finite_number(raw):
    value = float(raw)
    if not math.isfinite(value):
        raise ValueError("유한한 JSON 숫자가 필요합니다.")
    return value


def document(project: str, name: str, pointer: str = "") -> Json:
    root = project_root(project)
    relative = PROJECTS[project]["documents"].get(name)
    if not relative:
        raise ValueError("list_projects의 documents에서 문서 이름을 선택하세요.")

    data = load_bytes(local_path(root, relative), 8 * 1024 * 1024)
    item = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique_object,
                      parse_float=finite_number, parse_constant=finite_number)
    value = walk_pointer(item, pointer)
    info = {**evidence(relative, data), "pointer": pointer}
    if isinstance(value, dict):
        info.update(kind="object", keys=list(value)[:60], count=len(value))
    elif isinstance(value, list):
        info.update(kind="array", count=len(value))
    else:
        info["kind"] = "value"

    if len(json.dumps(value, ensure_ascii=False).encode()) <= 6000:
        info["value"] = value
    else:
        info["truncated"] = True
        info["hint"] = "하위 키나 배열 번호를 pointer에 추가하세요."

    return info

