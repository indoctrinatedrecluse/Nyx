"""Host CLI checks: catalogue export, bundled theme listing and validation.

Runs nyx-host in its CLI modes (`--catalogue`, `--list-themes`, `--validate`,
`--help`) against the committed theme packs under themes/. The catalogue is
also compared with docs/theme-api.json so a stale export fails the test.
"""
import json

from nyx_harness import Checker, ROOT, require_host, run_host

THEMES = ROOT / "themes"
CATALOGUE_DOC = ROOT / "docs" / "theme-api.json"

BUNDLED = {
    "nyx.ecosystem": "ecosystem",
    "nyx.holo-bloom": "holo-bloom",
    "nyx.retro-deck": "retro-deck",
    "nyx.samurai": "samurai",
    "nyx.starship": "starship",
}

REQUIRED_COMMANDS = (
    "transport.play", "transport.toggle", "transport.toggleReplayGain",
    "queue.jump", "queue.enqueue", "queue.reorder", "queue.dequeue",
    "queue.cycleRepeat", "queue.toggleShuffle",
    "volume.setLevel", "volume.setMuted",
    "equalizer.toggle", "equalizer.setBand", "equalizer.setPreamp",
    "equalizer.setBalance", "equalizer.nextPreset", "equalizer.reset",
    "seek.seekTo", "seek.seekBy",
    "library.refresh", "library.search", "library.select",
    "playlists.create", "playlists.add", "playlists.remove", "playlists.reorder",
    "playlists.activate", "playlists.play", "playlists.delete",
    "audio.select",
    "window.close", "window.minimize", "window.toggleAlwaysOnTop",
    "window.move", "window.resize", "window.setOpacity",
)

# (command, argument, min, max)
BOUNDS = (
    ("volume.setLevel", "level", 0, 1),
    ("equalizer.setBand", "band", 0, 9),
    ("equalizer.setBand", "value", -12, 12),
    ("equalizer.setPreamp", "value", -12, 12),
    ("equalizer.setBalance", "value", -1, 1),
    ("window.resize", "width", 200, 8192),
    ("window.resize", "height", 150, 8192),
    ("window.setOpacity", "value", 0.2, 1),
)


def args_of(command):
    return {a["name"]: a for a in command.get("args", [])}


def main():
    checker = Checker("host CLI")
    check = checker.check
    if not require_host(checker):
        return checker.finish()

    # ---- --catalogue ---------------------------------------------------------
    rc, out, err = run_host("--catalogue")
    catalogue = None
    try:
        catalogue = json.loads(out)
    except ValueError as ex:
        check("--catalogue prints valid JSON", False, "%s :: %s" % (ex, (err or out)[:200]))
    if catalogue is not None:
        check("--catalogue exits 0", rc == 0, (rc, err[:200]))
        check("catalogue declares theme api 1.1, contract 0.4 and the standard tier",
              catalogue.get("themeApi") == "1.1" and catalogue.get("contract") == "0.4"
              and catalogue.get("tier") == "standard",
              {k: catalogue.get(k) for k in ("themeApi", "contract", "tier")})
        committed = None
        if CATALOGUE_DOC.is_file():
            committed = json.loads(CATALOGUE_DOC.read_text(encoding="utf-8"))
        check("catalogue matches the committed docs/theme-api.json", catalogue == committed,
              "regenerate with: nyx-host --catalogue > docs/theme-api.json")

        components = catalogue.get("components", [])
        names = [c.get("name") for c in components]
        check("catalogue lists all eleven components in order",
              names == ["transport", "queue", "volume", "equalizer", "seek", "library",
                        "playlists", "audio", "analysis", "source", "window"], names)
        check("every component is available",
              all(c.get("available") is True for c in components),
              [c.get("name") for c in components if not c.get("available")])
        check("every field and command is supported",
              all(f.get("supported") is True for c in components for f in c.get("fields", []))
              and all(cmd.get("supported") is True for c in components
                      for cmd in c.get("commands", [])))

        by_name = {c["name"]: c for c in components}
        commands = {cmd["name"]: cmd for c in components for cmd in c.get("commands", [])}
        missing = [name for name in REQUIRED_COMMANDS if name not in commands]
        check("catalogue carries the full command set", not missing, missing)
        check("out-of-scope commands are gone",
              "window.setShape" not in commands
              and "source.fetch" not in commands and "source.seek" not in commands
              and by_name.get("source", {}).get("commands") == [],
              sorted(n for n in commands if n.startswith("source.")))

        for command_name, arg_name, expected_min, expected_max in BOUNDS:
            arg = args_of(commands.get(command_name, {})).get(arg_name)
            ok = (arg is not None and arg.get("kind") == "number" and arg.get("required") is True
                  and arg.get("min") == expected_min and arg.get("max") == expected_max)
            check("catalogue bounds %s.%s to %s..%s" % (command_name, arg_name, expected_min,
                                                       expected_max),
                  ok, arg)

        slots = {s["name"]: s["dockWeight"] for s in catalogue.get("slots", [])}
        check("catalogue slots and dock weights match",
              slots == {"transport": 3, "volume": 3, "seek": 4, "queue": 4,
                        "library": 3, "window": 2}, slots)

    # ---- --list-themes -------------------------------------------------------
    rc, out, err = run_host("--list-themes", "--themes-dir", THEMES)
    lines = [line.strip() for line in out.splitlines() if line.strip()]
    found = {}
    for line in lines:
        parts = line.split()
        if len(parts) >= 3 and parts[0] in BUNDLED:
            found[parts[0]] = parts[1]
    check("--list-themes exits 0 and lists all five bundled packs",
          rc == 0 and "(invalid)" not in out and len(lines) == 5
          and sorted(found) == sorted(BUNDLED), (rc, lines, err[:160]))
    check("bundled packs all report version 1.2.0",
          all(v == "1.2.0" for v in found.values()), found)

    # ---- --validate per bundled pack ----------------------------------------
    for pack_id, folder in BUNDLED.items():
        rc, out, err = run_host("--validate", THEMES / folder)
        ok = (rc == 0 and ("theme %s 1.2.0" % pack_id) in out
              and "elements:" in out and "slots filled:" in out)
        check("--validate accepts bundled pack %s" % pack_id, ok,
              "rc=%d :: %s" % (rc, (err or out).strip()[:240]))

    rc, out, err = run_host("--validate", THEMES / "ecosystem")
    check("ecosystem pack reports its window shape and slot coverage",
          rc == 0 and "window shape:" in out and "region pieces" in out
          and "slots filled:" in out, out[:260])

    rc, out, err = run_host("--themes-dir", THEMES, "--validate", "nyx.holo-bloom")
    check("--validate resolves a pack by id", rc == 0 and "theme nyx.holo-bloom" in out,
          (rc, err[:200]))
    rc, out, err = run_host("--themes-dir", THEMES, "--validate", "nyx.missing")
    check("--validate reports an unknown pack id", rc == 1 and "was not found" in err,
          (rc, err[:200]))

    # ---- misc CLI ------------------------------------------------------------
    rc, out, err = run_host("--help")
    check("--help prints usage", rc == 0 and "--validate" in out and "--catalogue" in out,
          (rc, out[:120]))
    rc, out, err = run_host("--catalogue", "--bogus")
    check("unknown arguments are rejected with rc 2",
          rc == 2 and "unknown argument" in err and "--bogus" in err, (rc, err[:200]))

    return checker.finish()


if __name__ == "__main__":
    raise SystemExit(main())
