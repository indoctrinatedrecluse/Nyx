"""Theme pack validation checks driven through `nyx-host --validate`.

Every pack is generated into a temporary directory: valid packs (api ranges,
bounded command arguments at their edges, parts) must pass, and each broken
pack must fail with a diagnostic that names the file and explains the error.
"""
import json
import re
import shutil
import tempfile
from pathlib import Path

from nyx_harness import Checker, require_host, run_host


def base_manifest(**overrides):
    data = {
        "id": "test.mini",
        "name": "Mini Pack",
        "version": "1.0.0",
        "api": "1.0",
        "tier": "standard",
        "entry": "interface/main.theme",
    }
    data.update(overrides)
    return data


def action(command, **args):
    body = {"command": command}
    if args:
        body["args"] = args
    return body


def rect(element_id, x=20, y=340, w=80, h=40, on=None):
    el = {"element": element_id, "type": "rect", "x": x, "y": y, "w": w, "h": h,
          "fill": "#ffb347", "radius": 8}
    if on is not None:
        el["on"] = on
    return el


ALL_ABSENT = {
    "transport": "absent", "volume": "absent", "seek": "absent",
    "queue": "absent", "library": "absent", "window": "absent",
}


def base_doc(elements=None, slots=None):
    if elements is None:
        elements = [
            rect("btn-play", y=340, on={"click": {"command": "transport.toggle"}}),
            {
                "element": "vol", "type": "slider",
                "x": 120, "y": 340, "w": 180, "h": 32,
                "command": "volume.setLevel",
                "bind": {"value": {"component": "volume", "field": "level"}},
            },
            {
                "element": "title", "type": "text",
                "x": 20, "y": 20, "w": 300, "h": 30, "color": "#ffffff",
                "bind": {"text": {"component": "transport", "field": "track.title"}},
            },
        ]
    if slots is None:
        slots = {
            "transport": ["btn-play"], "volume": ["vol"], "seek": "absent",
            "queue": "absent", "library": "absent", "window": "absent",
        }
    return {
        "api": "1.0",
        "document": "main",
        "window": {
            "size": [640, 400],
            "title": "Mini",
            "transparent": True,
            "background": "#0a0a12",
            "shape": [{"type": "rect", "x": 0, "y": 0, "w": 640, "h": 400, "radius": 24}],
        },
        "slots": slots,
        "elements": elements,
    }


def click_doc(actions):
    elements = [rect("btn-%d" % i, on={"click": act}) for i, act in enumerate(actions)]
    return base_doc(elements, ALL_ABSENT)


def slider_doc(command):
    element = {"element": "band", "type": "slider", "x": 20, "y": 20, "w": 200, "h": 32,
               "command": command}
    return base_doc([element], ALL_ABSENT)


class Packs:
    """Writes packs into one temp directory and runs `nyx-host --validate`."""

    def __init__(self, root):
        self.root = Path(root)
        self.counter = 0

    def write(self, manifest=None, main=None, raw_manifest=None, raw_main=None, extra=None):
        self.counter += 1
        pack = self.root / ("pack-%02d" % self.counter)
        (pack / "interface").mkdir(parents=True)
        if raw_manifest is not None:
            (pack / "manifest.json").write_text(raw_manifest, encoding="utf-8")
        elif manifest is not None:
            (pack / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        if raw_main is not None:
            (pack / "interface" / "main.theme").write_text(raw_main, encoding="utf-8")
        elif main is not None:
            (pack / "interface" / "main.theme").write_text(json.dumps(main, indent=2),
                                                           encoding="utf-8")
        for rel, content in (extra or {}).items():
            path = pack / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            if isinstance(content, str):
                path.write_text(content, encoding="utf-8")
            else:
                path.write_text(json.dumps(content, indent=2), encoding="utf-8")
        return pack

    def valid(self, **overrides):
        return self.write(base_manifest(**overrides), base_doc())

    def run(self, pack):
        return run_host("--validate", pack)


def main():
    checker = Checker("theme pack validation")
    check = checker.check
    if not require_host(checker):
        return checker.finish()
    root = Path(tempfile.mkdtemp(prefix="nyx-packs-"))
    packs = Packs(root)

    def reject(pack, needles, label):
        rc, out, err = packs.run(pack)
        text = err + "\n" + out
        missing = [n for n in needles if n not in text]
        check(label, rc == 1 and not missing,
              "rc=%d missing=%r :: %s" % (rc, missing, text.strip()[:280]))

    try:
        # ---- valid packs -----------------------------------------------------
        rc, out, err = packs.run(packs.valid())
        check("minimal api 1.0 pack validates", rc == 0,
              "rc=%d :: %s" % (rc, (err or out).strip()[:240]))
        check("summary names theme, documents and counts",
              'theme test.mini 1.0.0 "Mini Pack"' in out
              and "documents: interface/main.theme" in out
              and "elements: 3, bindings: 2, commands: 2, parts: 0" in out, out[:300])
        check("summary reports window shape and slot coverage",
              "window shape: 1 region pieces" in out
              and "slots filled: transport, volume | absent: seek, queue, library, window | "
                  "substituted: none" in out, out[:400])

        rc, out, err = packs.run(packs.write(
            base_manifest(api="1.1", tier="standard"),
            dict(base_doc(), api="1.1")))
        check("api 1.1 pack validates on a 1.1 host", rc == 0,
              "rc=%d :: %s" % (rc, (err or out).strip()[:240]))

        rc, out, err = packs.run(packs.write(
            base_manifest(api=">=1.0 <2.0"), dict(base_doc(), api="1.x")))
        check("range syntax (>=1.0 <2.0, 1.x) validates", rc == 0,
              "rc=%d :: %s" % (rc, (err or out).strip()[:240]))

        rc, out, err = packs.run(packs.write({
            k: v for k, v in base_manifest().items() if k not in ("tier", "entry")
        }, base_doc()))
        check("manifest tier defaults to standard and entry to interface/main.theme", rc == 0,
              "rc=%d :: %s" % (rc, (err or out).strip()[:240]))

        # A valid part document is included and counted.
        part = {"api": "1.0", "document": "deck", "elements": [
            rect("deck-bg", x=0, y=0, w=50, h=50),
        ]}
        main_with_part = base_doc([
            {"element": "deck", "type": "part", "source": "interface/deck.theme",
             "x": 0, "y": 0, "w": 100, "h": 100},
        ], ALL_ABSENT)
        rc, out, err = packs.run(packs.write(base_manifest(), main_with_part,
                                             extra={"interface/deck.theme": part}))
        check("valid part document is compiled and counted",
              rc == 0 and "parts: 1" in out
              and "documents: interface/main.theme, interface/deck.theme" in out,
              "rc=%d :: %s" % (rc, (out or err).strip()[:260]))

        # ---- api range rejections -------------------------------------------
        reject(packs.valid(api="1.2"),
               ["manifest.json:", "api range \"1.2\" does not include host theme api 1.1"],
               "manifest api 1.2 is rejected with the host api version")
        rc, out, err = packs.run(packs.valid(api="1.2"))
        check("manifest api rejection carries a file and line",
              rc == 1 and re.search(r"manifest\.json:\d+: api: api range", err) is not None,
              err.strip()[:240])

        reject(packs.valid(api="2.0"),
               ["manifest.json:", "api range \"2.0\" does not include host theme api 1.1"],
               "manifest api 2.0 is rejected")
        reject(packs.valid(api="banana"),
               ["manifest.json:", "cannot parse \"banana\" in api range \"banana\""],
               "unparseable api range is rejected")
        reject(packs.write(base_manifest(api="1.0"), dict(base_doc(), api="1.2")),
               ["interface/main.theme:", "api range \"1.2\" does not include host theme api 1.1"],
               "interface document api 1.2 is rejected")
        reject(packs.write(base_manifest(api="1.0"), dict(base_doc(), api="2.0")),
               ["interface/main.theme:", "api range \"2.0\" does not include host theme api 1.1"],
               "interface document api 2.0 is rejected")

        # ---- bounded literal command arguments -------------------------------
        bad_actions = [
            action("equalizer.setBand", band=99, value=3),
            action("equalizer.setBand", band=3, value=13),
            action("equalizer.setBand", band=3, value=-12.5),
            action("volume.setLevel", level=7),
            action("window.resize", width=50, height=300),
            action("window.resize", width=300, height=20),
            action("window.setOpacity", value=5),
            action("equalizer.setBalance", value=-2),
            action("equalizer.setPreamp", value=12.5),
        ]
        pack = packs.write(base_manifest(), click_doc(bad_actions))
        rc, out, err = packs.run(pack)
        check("out-of-range literal arguments are rejected", rc == 1,
              "rc=%d :: %s" % (rc, err.strip()[:240]))
        expected_messages = [
            'argument "band": must be between 0 and 9 (got 99)',
            'argument "value": must be between -12 and 12 (got 13)',
            'argument "value": must be between -12 and 12 (got -12.5)',
            'argument "level": must be between 0 and 1 (got 7)',
            'argument "width": must be between 200 and 8192 (got 50)',
            'argument "height": must be between 150 and 8192 (got 20)',
            'argument "value": must be between 0.2 and 1 (got 5)',
            'argument "value": must be between -1 and 1 (got -2)',
            'argument "value": must be between -12 and 12 (got 12.5)',
        ]
        missing = [msg for msg in expected_messages if msg not in err]
        check("each bounded argument reports its range and value", not missing, missing)
        check("bounded argument error is located at the action",
              re.search(r'interface/main\.theme:\d+: elements\[0\] "btn-0"\.on\.click: '
                        r'argument "band": must be between 0 and 9 \(got 99\)', err) is not None,
              err.strip()[:240])

        edge_actions = [
            action("equalizer.setBand", band=0, value=-12),
            action("equalizer.setBand", band=9, value=12),
            action("equalizer.setPreamp", value=-12),
            action("equalizer.setBalance", value=1),
            action("volume.setLevel", level=0),
            action("window.resize", width=200, height=150),
            action("window.resize", width=8192, height=8192),
            action("window.setOpacity", value=0.2),
            action("window.setOpacity", value=1),
            action("playlists.create", name="Chill"),
        ]
        rc, out, err = packs.run(packs.write(base_manifest(), click_doc(edge_actions)))
        check("inclusive range boundaries are accepted", rc == 0,
              "rc=%d :: %s" % (rc, (err or out).strip()[:260]))

        # ---- command and argument validation ---------------------------------
        command_actions = [
            action("source.fetch"),
            action("window.setShape"),
            action("seek.to", positionMs=1000),
            {"command": "playlists.create"},
            action("transport.toggle", bogus=1),
        ]
        pack = packs.write(base_manifest(), click_doc(command_actions))
        rc, out, err = packs.run(pack)
        command_messages = [
            'unknown command "source.fetch"',
            'unknown command "window.setShape"',
            'unknown command "seek.to"',
            'command "playlists.create" requires argument "name"',
            'command "transport.toggle" has no argument "bogus"',
        ]
        missing = [msg for msg in command_messages if msg not in err]
        check("unknown commands, missing arguments and extra arguments are rejected",
              rc == 1 and not missing, (rc, missing))

        reject(packs.write(base_manifest(), slider_doc("transport.toggle")),
               ["interface/main.theme:",
                'command "transport.toggle" cannot be driven by a slider or dial '
                "(needs one numeric argument left for the dragged value)"],
               "slider command without a free numeric argument is rejected")
        reject(packs.write(base_manifest(), slider_doc(
                   {"command": "equalizer.setBand", "args": {"band": 3, "value": 2}})),
               ["interface/main.theme:",
                'command "equalizer.setBand" cannot be driven by a slider or dial'],
               "slider command with all arguments supplied is rejected")
        reject(packs.write(base_manifest(), slider_doc(
                   {"command": "equalizer.setBand", "args": {"band": 99}})),
               ["interface/main.theme:", 'argument "band": must be between 0 and 9 (got 99)',
                'elements[0] "band".command.args.band'],
               "slider command extra arguments are range-checked")
        reject(packs.write(base_manifest(), click_doc(
                   [action("seek.seekTo", positionMs="far")])),
               ["interface/main.theme:",
                'elements[0] "btn-0".on.click: argument "positionMs": needs a number or boolean value'],
               "non-numeric literal for a numeric argument is rejected")

        # ---- manifest diagnostics --------------------------------------------
        reject(packs.write(None, base_doc()),
               ["manifest.json not found"],
               "pack without manifest.json is rejected")
        reject(packs.write(raw_manifest='{\n  "id": "test.mini",\n', main=base_doc()),
               ["manifest.json:", "manifest.json is not a JSON object"],
               "manifest that is not valid JSON is rejected")
        missing_id = base_manifest()
        missing_id.pop("id")
        reject(packs.write(missing_id, base_doc()),
               ["manifest.json", "id: required string is missing"],
               "manifest missing id is rejected")
        reject(packs.valid(id="Bad ID"),
               ["manifest.json:", "id: must be lowercase letters, digits, dot, dash or underscore"],
               "manifest id with uppercase or spaces is rejected")
        reject(packs.valid(version="1.0"),
               ["manifest.json:", "version: must look like 1.2.3"],
               "manifest version not in x.y.z form is rejected")
        reject(packs.valid(tier="scripted"),
               ["manifest.json:",
                'tier "scripted" is not loaded by this host; only the standard tier is supported'],
               "non-standard tier is rejected")
        reject(packs.valid(permissions=["network"]),
               ["manifest.json:", "standard-tier themes cannot request permissions (network)"],
               "standard-tier permissions are rejected")
        reject(packs.valid(preview="assets/missing.png"),
               ["manifest.json:",
                'preview asset "assets/missing.png" was not found inside the pack'],
               "missing preview asset is rejected")
        reject(packs.valid(entry="../outside.theme"),
               ["manifest.json:",
                "must be a relative path to a .theme document inside the pack"],
               "entry path escaping the pack is rejected")
        reject(packs.valid(slots={"transport": "btn-play"}),
               ["manifest.json:",
                'the manifest may only mark a slot "absent"; element mappings belong in the '
                "interface document"],
               "manifest slot mapping is rejected")
        reject(packs.valid(slots={"bogus": "absent"}),
               ["manifest.json:", 'slots.bogus:', 'unknown slot "bogus"'],
               "manifest unknown slot is rejected")
        reject(packs.valid(slots=[]),
               ["manifest.json:", "slots: must be an object"],
               "manifest slots that are not an object are rejected")

        # ---- interface document diagnostics ----------------------------------
        reject(packs.write(base_manifest(), raw_main='{\n  "api": "1.0",\n'),
               ["interface/main.theme:", "not a JSON object"],
               "interface document that is not valid JSON is rejected")
        reject(packs.write(base_manifest(entry="interface/nope.theme"), None),
               ["interface/nope.theme", "document not found"],
               "missing entry document is rejected")

        no_window = base_doc()
        no_window.pop("window")
        reject(packs.write(base_manifest(), no_window),
               ["interface/main.theme:", 'window: the entry document needs a "window" object '
                'with "size"'],
               "entry document without window is rejected")

        bad_size = base_doc()
        bad_size["window"]["size"] = [100, 100]
        reject(packs.write(base_manifest(), bad_size),
               ["interface/main.theme:", "window.size: must be between 200x150 and 7680x4320"],
               "window size below the minimum is rejected")

        bad_points = base_doc()
        bad_points["window"]["shape"] = [{"type": "polygon", "points": [[0, 0], [10, 10]]}]
        reject(packs.write(base_manifest(), bad_points),
               ["interface/main.theme:", "window.shape[0].points: polygon needs \"points\""],
               "shape polygon with fewer than three points is rejected")

        bad_op = base_doc()
        bad_op["window"]["shape"] = [{"op": "xor", "type": "rect", "x": 0, "y": 0, "w": 10, "h": 10}]
        reject(packs.write(base_manifest(), bad_op),
               ["interface/main.theme:", "window.shape[0].op: must be add or subtract"],
               "unknown shape region operation is rejected")

        bad_shape_type = base_doc()
        bad_shape_type["window"]["shape"] = [{"type": "triangle"}]
        reject(packs.write(base_manifest(), bad_shape_type),
               ["interface/main.theme:", "window.shape[0].type: must be rect, ellipse or polygon"],
               "unknown shape region type is rejected")

        unknown_type = base_doc([{"element": "cv", "type": "canvas", "x": 0, "y": 0, "w": 10, "h": 10}],
                                ALL_ABSENT)
        reject(packs.write(base_manifest(), unknown_type),
               ["interface/main.theme:", 'unknown element type "canvas"'],
               "unknown element type is rejected")

        duplicate = base_doc([rect("dup"), rect("dup", x=120)], ALL_ABSENT)
        reject(packs.write(base_manifest(), duplicate),
               ["interface/main.theme:", 'duplicate element id "dup"'],
               "duplicate element id is rejected")

        bad_id = base_doc([rect("1bad")], ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_id),
               ["interface/main.theme:",
                "ids use letters, digits, dot, dash and underscore, starting with a letter or underscore"],
               "element id starting with a digit is rejected")

        missing_w = base_doc([{"element": "tiny", "type": "rect", "x": 0, "y": 0, "h": 10}],
                             ALL_ABSENT)
        reject(packs.write(base_manifest(), missing_w),
               ["interface/main.theme:", 'missing "w" (width in pixels)'],
               "element without width is rejected")

        not_array = base_doc(None, ALL_ABSENT)
        not_array["elements"] = {}
        reject(packs.write(base_manifest(), not_array),
               ["interface/main.theme:", '"elements" must be an array of element objects'],
               "elements that are not an array are rejected")

        bad_component = base_doc([{
            "element": "t", "type": "text", "x": 0, "y": 0, "w": 10, "h": 10,
            "bind": {"text": {"component": "nope", "field": "x"}},
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_component),
               ["interface/main.theme:",
                'unknown component "nope" (catalogue: transport, queue, volume, equalizer, seek, '
                "library, playlists, audio, analysis, source, window)"],
               "binding to an unknown component is rejected")

        bad_field = base_doc([{
            "element": "t", "type": "text", "x": 0, "y": 0, "w": 10, "h": 10,
            "bind": {"text": {"component": "volume", "field": "loudness"}},
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_field),
               ["interface/main.theme:",
                'component "volume" has no field "loudness" (fields: level, muted)'],
               "binding to an unknown field is rejected")

        conflict = base_doc([{
            "element": "t", "type": "text", "x": 0, "y": 0, "w": 10, "h": 10, "text": "Static",
            "bind": {"text": {"component": "transport", "field": "track.title"}},
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), conflict),
               ["interface/main.theme:", 'property "text" is set both statically and in "bind"'],
               "static and bound property conflict is rejected")

        bad_item = base_doc([{
            "element": "t", "type": "text", "x": 0, "y": 0, "w": 10, "h": 10,
            "bind": {"text": {"item": "title"}},
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_item),
               ["interface/main.theme:", '"item" bindings are only valid inside a list template'],
               "item binding outside a list template is rejected")

        bad_slot = base_doc()
        bad_slot["slots"] = {"bogus": "absent"}
        reject(packs.write(base_manifest(), bad_slot),
               ["interface/main.theme:",
                'slots.bogus: unknown slot "bogus" (transport, volume, seek, queue, library, window)'],
               "unknown slot in the interface document is rejected")

        ghost_slot = base_doc()
        ghost_slot["slots"] = {"transport": ["ghost"]}
        reject(packs.write(base_manifest(), ghost_slot),
               ["interface/main.theme:", 'slot "transport" references unknown element id "ghost"'],
               "slot mapped to an unknown element id is rejected")

        empty_slot = base_doc()
        empty_slot["slots"] = {"transport": []}
        reject(packs.write(base_manifest(), empty_slot),
               ["interface/main.theme:",
                'an empty map fills nothing; use "absent" to leave the slot out on purpose'],
               "empty slot mapping list is rejected")

        bad_event = base_doc([rect("b", on={"hover": {"command": "transport.toggle"}})],
                             ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_event),
               ["interface/main.theme:", 'unknown event "hover" (click, press, release, drag)'],
               "unknown event name is rejected")

        bad_drag = base_doc([rect("b", on={"drag": {"command": "transport.toggle"}})],
                            ALL_ABSENT)
        reject(packs.write(base_manifest(), bad_drag),
               ["interface/main.theme:", '"drag" only supports the window.move command'],
               "drag bound to a non-move command is rejected")

        missing_asset = base_doc([{
            "element": "art", "type": "image", "x": 0, "y": 0, "w": 64, "h": 64,
            "src": "assets/nope.png",
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), missing_asset),
               ["interface/main.theme:", 'asset "assets/nope.png" was not found inside the pack'],
               "missing image asset is rejected")

        escape_asset = base_doc([{
            "element": "art", "type": "image", "x": 0, "y": 0, "w": 64, "h": 64,
            "src": "../outside.png",
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), escape_asset),
               ["interface/main.theme:", 'asset "../outside.png" was not found inside the pack'],
               "image path escaping the pack is rejected")

        missing_part = base_doc([{
            "element": "deck", "type": "part", "source": "interface/missing.theme",
            "x": 0, "y": 0, "w": 100, "h": 100,
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), missing_part),
               ["interface/missing.theme", "document not found"],
               "missing part document is rejected")

        part_a = {"api": "1.0", "document": "a", "elements": [{
            "element": "pa", "type": "part", "source": "interface/b.theme",
            "x": 0, "y": 0, "w": 50, "h": 50,
        }]}
        part_b = {"api": "1.0", "document": "b", "elements": [{
            "element": "pb", "type": "part", "source": "interface/a.theme",
            "x": 0, "y": 0, "w": 50, "h": 50,
        }]}
        cycle = base_doc([{
            "element": "deck", "type": "part", "source": "interface/a.theme",
            "x": 0, "y": 0, "w": 100, "h": 100,
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), cycle,
                           extra={"interface/a.theme": part_a, "interface/b.theme": part_b}),
               ["part cycle: this document includes itself"],
               "part include cycle is rejected")

        window_in_part = base_doc([{
            "element": "deck", "type": "part", "source": "interface/deck.theme",
            "x": 0, "y": 0, "w": 100, "h": 100,
        }], ALL_ABSENT)
        reject(packs.write(base_manifest(), window_in_part, extra={
            "interface/deck.theme": {"api": "1.0", "document": "deck",
                                     "window": {"size": [640, 400]}, "elements": []},
        }),
               ["interface/deck.theme:", '"window" is only allowed in the entry document'],
               "window block inside a part document is rejected")
    finally:
        shutil.rmtree(root, ignore_errors=True)

    return checker.finish()


if __name__ == "__main__":
    raise SystemExit(main())
