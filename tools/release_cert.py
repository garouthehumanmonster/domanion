#!/usr/bin/env python3
"""Gate 43 Release Candidate Certifier and release_manifest.json generator."""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import sys
import time

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
if str(REPO_ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(REPO_ROOT / "tools"))

from gate_check import strip_cpp_comments_and_strings  # noqa: E402

CPP_EXTS = {".cpp", ".hpp", ".h", ".c"}
RAW_GL_RE = re.compile(r"\bgl[A-Z][A-Za-z0-9_]*\s*\(")
KEY_DOCS = ("docs/ARCH_MANIFEST.md", "docs/render_contracts.md")
LOC_CEILING = 800


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_gate_check(skip_build: bool, skip_render: bool) -> tuple[bool, int, str]:
    cmd = [sys.executable, "-B", str(REPO_ROOT / "tools" / "gate_check.py")]
    if skip_build:
        cmd.append("--skip-build")
    if skip_render:
        cmd.append("--skip-render")
    proc = subprocess.run(
        cmd,
        cwd=REPO_ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode == 0, proc.returncode, proc.stdout


def audit_src_app_raw_gl() -> list[str]:
    hits: list[str] = []
    app_dir = REPO_ROOT / "src" / "app"
    for path in sorted(p for p in app_dir.rglob("*") if p.is_file() and p.suffix in CPP_EXTS):
        rel = path.relative_to(REPO_ROOT).as_posix()
        raw = path.read_text(encoding="utf-8", errors="replace")
        stripped = strip_cpp_comments_and_strings(raw)
        lines = raw.splitlines()
        for match in RAW_GL_RE.finditer(stripped):
            line_no = stripped.count("\n", 0, match.start()) + 1
            snippet = lines[line_no - 1].strip() if line_no <= len(lines) else ""
            hits.append(f"{rel}:{line_no}: {match.group(0)} -> {snippet[:100]}")
    return hits


def audit_loc_ratchet() -> list[dict[str, object]]:
    debt: list[dict[str, object]] = []
    src_dir = REPO_ROOT / "src"
    for path in sorted(p for p in src_dir.rglob("*") if p.is_file() and p.suffix in CPP_EXTS):
        count = sum(1 for _ in path.open("r", encoding="utf-8", errors="replace"))
        if count > LOC_CEILING:
            debt.append({"path": path.relative_to(REPO_ROOT).as_posix(), "loc": count})
    debt.sort(key=lambda item: int(item["loc"]), reverse=True)
    return debt


def collect_hashes() -> dict[str, dict[str, str]]:
    shaders: dict[str, str] = {}
    shader_dir = REPO_ROOT / "assets" / "shaders"
    if shader_dir.is_dir():
        for p in sorted(f for f in shader_dir.rglob("*") if f.is_file()):
            shaders[p.relative_to(REPO_ROOT).as_posix()] = sha256_file(p)

    docs: dict[str, str] = {}
    for rel in KEY_DOCS:
        p = REPO_ROOT / rel
        if p.is_file():
            docs[rel] = sha256_file(p)

    binaries: dict[str, str] = {}
    build_dir = REPO_ROOT / "build"
    if build_dir.is_dir():
        for p in sorted(f for f in build_dir.glob("*.exe") if f.is_file()):
            binaries[p.relative_to(REPO_ROOT).as_posix()] = sha256_file(p)

    return {"shaders": shaders, "docs": docs, "binaries": binaries}


def main() -> int:
    parser = argparse.ArgumentParser(description="Gate 43 Release Candidate Certifier")
    parser.add_argument("--skip-build", action="store_true", help="Forward --skip-build to gate_check.py")
    parser.add_argument("--skip-render", action="store_true", help="Forward --skip-render to gate_check.py")
    parser.add_argument("--out", default="build/release_manifest.json", help="Output manifest path")
    parser.add_argument("--dry-run", action="store_true", help="Print manifest JSON to stdout without writing")
    args = parser.parse_args()

    gate_ok, gate_rc, gate_out = run_gate_check(args.skip_build, args.skip_render)
    print(gate_out.rstrip())

    gl_hits = audit_src_app_raw_gl()
    if gl_hits:
        print(f"[FAIL] RAW_GL_APP: {len(gl_hits)} raw gl*( call(s) in src/app/")
        for hit in gl_hits[:20]:
            print(f"  {hit}")
    else:
        print("[PASS] RAW_GL_APP: 0 raw gl*( calls in src/app/")

    loc_debt = audit_loc_ratchet()
    print(f"[ADVISORY] LOC_RATCHET (>{LOC_CEILING} LOC): {len(loc_debt)} tracked file(s)")
    for entry in loc_debt:
        print(f"  {entry['loc']:5d}  {entry['path']}")

    hashes = collect_hashes()
    binaries_ok = bool(hashes["binaries"]) or args.skip_build
    if not binaries_ok:
        print("[FAIL] BINARIES: no build/*.exe artifacts found for release certification")

    manifest = {
        "gate": 43,
        "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "ok": gate_ok and not gl_hits and binaries_ok,
        "gate_check": {
            "ok": gate_ok,
            "exit_code": gate_rc,
            "skip_build": args.skip_build,
            "skip_render": args.skip_render,
        },
        "raw_gl_in_app": gl_hits,
        "binaries_ok": binaries_ok,
        "loc_ratchet_ceiling": LOC_CEILING,
        "loc_ratchet_debt": loc_debt,
        "hashes": hashes,
    }

    text = json.dumps(manifest, indent=2) + "\n"
    if args.dry_run:
        print(text, end="")
    else:
        out_path = REPO_ROOT / args.out
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(text, encoding="utf-8")
        print(f"[INFO] Wrote manifest: {out_path}")

    return 0 if manifest["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
