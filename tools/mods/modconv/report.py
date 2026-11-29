"""The one report model: printed by the CLI, written as modconv-report.json, read by the app.

JSON (version 2):
  {"version": 2, "input": {"path": ..., "kind": ...}, "pc_vanilla": bool,
   "counts": {"converted": n, "reused": n, "skipped": n, "failed": n, "partial": n},
   "items": [{"path", "status", "format"?, "kind"?, "reason"?, "children"?: [items]}]}
counts cover the top-level items. kind names the failure (havok_physics, texture_format, ...).
The app's reader is src/mgr_mods_report.cpp; keep both in step.
"""
import json
import os
from dataclasses import dataclass, field, replace

VERSION = 2
REPORT_NAME = "modconv-report.json"

CONVERTED = "converted"
REUSED = "reused"      # unchanged from PC vanilla, so the 360 original is used
SKIPPED = "skipped"    # not game data
FAILED = "failed"      # not converted; reason says why
PARTIAL = "partial"    # an archive where some children failed (their 360 originals are kept)
STATUSES = (CONVERTED, REUSED, SKIPPED, FAILED, PARTIAL)
PROBLEM_STATUSES = (FAILED, PARTIAL)


@dataclass(frozen=True)
class Item:
    path: str
    status: str
    format: str = ""
    kind: str = ""
    reason: str = ""
    children: tuple = ()

    def __post_init__(self):
        if self.status not in STATUSES:
            raise ValueError(f"unknown status {self.status}")

    def with_reason(self, extra):
        return replace(self, reason=self.reason + extra)

    def to_json(self):
        out = {"path": self.path, "status": self.status}
        for key in ("format", "kind", "reason"):
            if getattr(self, key):
                out[key] = getattr(self, key)
        if self.children:
            out["children"] = [c.to_json() for c in self.children]
        return out

    @classmethod
    def from_json(cls, data):
        return cls(data["path"], data["status"], data.get("format", ""), data.get("kind", ""),
                   data.get("reason", ""), tuple(cls.from_json(c) for c in data.get("children", ())))


@dataclass(frozen=True)
class Report:
    input_path: str
    input_kind: str
    pc_vanilla: bool
    items: tuple = field(default_factory=tuple)

    @property
    def failed(self):
        return any(i.status in PROBLEM_STATUSES for i in self.items)

    def counts(self):
        out = {s: 0 for s in STATUSES}
        for item in self.items:
            out[item.status] += 1
        return out

    def problems(self):
        """One reason per file that was not converted (children of an archive listed one by one)."""
        lines = []
        for item in self.items:
            failed_children = [c for c in item.children if c.status == FAILED]
            if item.status in PROBLEM_STATUSES and not failed_children:
                lines.append(item.reason or f"{item.path}: {item.status}")
            lines.extend(c.reason or f"{c.path}: failed" for c in failed_children)
        return lines

    def to_json(self):
        return {"version": VERSION,
                "input": {"path": self.input_path, "kind": self.input_kind},
                "pc_vanilla": self.pc_vanilla,
                "counts": self.counts(),
                "items": [i.to_json() for i in self.items]}

    @classmethod
    def from_json(cls, data):
        if data.get("version") != VERSION:
            raise ValueError(f"report version {data.get('version')} is not {VERSION}")
        return cls(data["input"]["path"], data["input"]["kind"], data["pc_vanilla"],
                   tuple(Item.from_json(i) for i in data["items"]))

    def write(self, out_dir):
        os.makedirs(out_dir, exist_ok=True)
        with open(os.path.join(out_dir, REPORT_NAME), "w") as f:
            json.dump(self.to_json(), f, indent=1)

    def summary(self):
        lines = []
        for item in self.items:
            line = f"{item.status:10s} {item.path}"
            if item.reason:
                line += f"  ({item.reason})"
            lines.append(line)
            for child in item.children:
                if child.status == FAILED or (child.status == CONVERTED and child.format != "same"):
                    lines.append(f"    {child.status:8s} {child.path}  {child.reason}".rstrip())
        counts = self.counts()
        lines.append(", ".join(f"{counts[s]} {s}" for s in STATUSES if counts[s]) or "nothing to convert")
        return "\n".join(lines)
