#!/usr/bin/env python3
"""Verify single-file .nyx ZIP archive validation, extraction, and security limits."""

import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nyx_harness as h  # noqa: E402


def run_validate(target: Path):
    env = dict(os.environ)
    qt = env.get("QTDIR") or env.get("QT_ROOT_DIR")
    if qt:
        env["PATH"] = os.path.join(qt, "bin") + os.pathsep + env.get("PATH", "")
    r = subprocess.run([str(h.HOST), "--validate", str(target)],
                       capture_output=True, text=True, env=env, timeout=20)
    return r.returncode, (r.stdout + r.stderr).strip()


def pack_dir(src: Path, dest: Path, compression: int) -> None:
    with zipfile.ZipFile(dest, "w", compression=compression) as zf:
        for p in sorted(src.rglob("*")):
            if p.is_file():
                zf.write(p, p.relative_to(src).as_posix())


def main() -> int:
    chk = h.Checker("Single-file .nyx archive validation")
    themes = h.ROOT / "themes"

    with tempfile.TemporaryDirectory(prefix="nyx-archive-") as tmp:
        td = Path(tmp)

        # 1. Valid STORE archive
        store_nyx = td / "starship-store.nyx"
        pack_dir(themes / "starship", store_nyx, zipfile.ZIP_STORED)
        rc, out = run_validate(store_nyx)
        chk.check("valid STORE .nyx archive validates", rc == 0 and "nyx.starship" in out, f"rc={rc} {out[:160]}")

        # 2. Valid DEFLATE archive
        deflate_nyx = td / "retro-deck-deflate.nyx"
        pack_dir(themes / "retro-deck", deflate_nyx, zipfile.ZIP_DEFLATED)
        rc, out = run_validate(deflate_nyx)
        chk.check("valid DEFLATE .nyx archive validates", rc == 0 and "nyx.retro-deck" in out, f"rc={rc} {out[:160]}")

        # 3. Path traversal rejected
        evil_nyx = td / "traversal.nyx"
        with zipfile.ZipFile(evil_nyx, "w", compression=zipfile.ZIP_STORED) as zf:
            zf.writestr("../escape.txt", "boom")
        rc, out = run_validate(evil_nyx)
        chk.check("path traversal .nyx archive is rejected", rc != 0 and "unsafe path" in out.lower(), f"rc={rc} {out[:160]}")

        # 4. Corrupt non-ZIP rejected
        bad_nyx = td / "garbage.nyx"
        bad_nyx.write_bytes(b"not a zip archive at all")
        rc, out = run_validate(bad_nyx)
        chk.check("non-ZIP .nyx file is rejected", rc != 0, f"rc={rc} {out[:160]}")

        # 5. Entry count limit (> 256) rejected
        many_nyx = td / "too-many.nyx"
        with zipfile.ZipFile(many_nyx, "w", compression=zipfile.ZIP_STORED) as zf:
            for i in range(260):
                zf.writestr(f"f{i}.txt", "x")
        rc, out = run_validate(many_nyx)
        chk.check("archive exceeding 256 entries is rejected", rc != 0 and "too many entries" in out.lower(), f"rc={rc} {out[:160]}")

        # 6. model3d validation checks (bad extension, missing asset, traversal)
        def write_mini_pack(name: str, src_val: str) -> Path:
            pdir = td / name
            (pdir / "interface").mkdir(parents=True, exist_ok=True)
            (pdir / "manifest.json").write_text(
                '{"id":"test.m3d","name":"M3D","version":"1.0.0","api":"1.1","tier":"standard","entry":"interface/main.theme",'
                '"slots":{"transport":"absent","volume":"absent","seek":"absent","queue":"absent","library":"absent","window":"absent"}}',
                encoding="utf-8",
            )
            (pdir / "interface" / "main.theme").write_text(
                '{"api":"1.1","document":"main","window":{"size":[400,300],"title":"T"},'
                '"elements":[{"element":"m","type":"model3d","x":0,"y":0,"w":200,"h":200,"src":"' + src_val + '"}]}',
                encoding="utf-8",
            )
            return pdir

        rc, out = run_validate(write_mini_pack("m3d-ext", "assets/pic.png"))
        chk.check("model3d rejects non-glb/gltf extension", rc != 0 and ".glb or .gltf" in out, f"rc={rc} {out[:160]}")

        rc, out = run_validate(write_mini_pack("m3d-missing", "assets/nope.glb"))
        chk.check("model3d rejects missing .glb asset", rc != 0 and "not found" in out.lower(), f"rc={rc} {out[:160]}")

        rc, out = run_validate(write_mini_pack("m3d-escape", "../outside.glb"))
        chk.check("model3d rejects path escaping pack", rc != 0 and "not found" in out.lower(), f"rc={rc} {out[:160]}")

    return chk.finish()


if __name__ == "__main__":
    raise SystemExit(main())
