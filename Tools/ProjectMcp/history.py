"""여러 Codex 창에서 같은 로컬 기록을 읽을 수 있게 SQLite 트랜잭션으로 한 건씩 보관한다."""
from __future__ import annotations

import json
import re
import sqlite3
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Callable
from uuid import uuid4

MAX_RUNS = 500
MAX_BYTES = 48000
Json = dict[str, Any]


class History:
    def __init__(self, path: Path):
        self.path = path
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with closing(sqlite3.connect(self.path, timeout=10)) as db, db:
            db.execute("""
                CREATE TABLE IF NOT EXISTS results (
                    sequence INTEGER PRIMARY KEY,
                    id TEXT UNIQUE NOT NULL,
                    created TEXT NOT NULL,
                    project TEXT NOT NULL,
                    tool TEXT NOT NULL,
                    request TEXT NOT NULL,
                    result TEXT NOT NULL
                )
            """)

    def measure(self, project: str, tool: str, request: Json, inspect: Callable[[], Json]) -> Json:
        # 호출자가 보낸 임의 문자열과 채팅은 기록하지 않는다. 검증을 마친 조회의 인수와 결과만 저장한다.
        result = inspect()
        encoded = json.dumps(result, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
        if len(encoded.encode("utf-8")) > MAX_BYTES:
            raise ValueError("결과가 큽니다. 패스 이름 또는 하위 JSON 경로를 지정하세요.")

        run_id = uuid4().hex
        timestamp = datetime.now(timezone.utc).isoformat(timespec="milliseconds")
        args = json.dumps(request, ensure_ascii=False)
        with closing(sqlite3.connect(self.path, timeout=10)) as db, db:
            db.execute(
                "INSERT INTO results(id, created, project, tool, request, result) VALUES(?, ?, ?, ?, ?, ?)",
                (run_id, timestamp, project, tool, args, encoded),
            )
            db.execute(
                "DELETE FROM results WHERE sequence <= "
                "(SELECT sequence FROM results ORDER BY sequence DESC LIMIT 1 OFFSET ?)", (MAX_RUNS,)
            )

        return {"id": run_id, "created": timestamp, "project": project, "tool": tool,
                "request": request, "result": result}

    def recent(self, project: str, limit: int, offset: int = 0) -> Json:
        if not 1 <= limit <= 40 or offset < 0:
            raise ValueError("limit은 1~40, offset은 0 이상입니다.")
        with closing(sqlite3.connect(self.path, timeout=10)) as db:
            rows = db.execute(
                "SELECT id, created, project, tool, request FROM results "
                "WHERE (? = '' OR project = ?) ORDER BY sequence DESC LIMIT ? OFFSET ?",
                (project, project, limit + 1, offset),
            ).fetchall()
        return {"nextOffset": offset + limit if len(rows) > limit else None, "runs": [
            {"id": key, "created": date, "project": owner, "tool": tool, "request": json.loads(args)}
            for key, date, owner, tool, args in rows[:limit]
        ]}

    def read(self, key: str) -> Json:
        if not re.fullmatch(r"[0-9a-f]{32}", key):
            raise ValueError("list_results에서 반환한 id를 사용하세요.")

        with closing(sqlite3.connect(self.path, timeout=10)) as db:
            row = db.execute(
                "SELECT created, project, tool, request, result FROM results WHERE id = ?", (key,)
            ).fetchone()

        if not row:
            raise ValueError("보관된 결과가 없습니다.")
        date, project, tool, args, output = row
        return {"id": key, "created": date, "project": project, "tool": tool,
                "request": json.loads(args), "result": json.loads(output)}

    def compare(self, first: str, second: str) -> Json:
        before, after = self.read(first), self.read(second)
        if any(before[key] != after[key] for key in ("project", "tool")):
            raise ValueError("같은 프로젝트에서 같은 도구를 호출한 결과를 선택하세요.")

        left, right = before["result"], after["result"]
        fields = ("value",) if "value" in left and "value" in right else (
            "format", "techniques", "stages", "selectedPasses", "pixelTest", "analysis", "kind", "count", "keys"
        )
        changed = [name for name in fields if name in left or name in right
                   if json.dumps(left.get(name), ensure_ascii=False) != json.dumps(right.get(name), ensure_ascii=False)]

        summary = {
            "first": first,
            "second": second,
            "sameRequest": before["request"] == after["request"],
            "sameFileBytes": left["sha256"] == right["sha256"],
            "changedFields": changed,
            "firstPath": left["path"],
            "secondPath": right["path"],
        }
        if "pixelTest" in left or "pixelTest" in right:
            summary["pixelSamples"] = [item.get("pixelTest") for item in (left, right)]
        if "value" in fields:
            summary["values"] = [left["value"], right["value"]]

        return summary

