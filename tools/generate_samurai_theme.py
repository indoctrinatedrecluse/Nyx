#!/usr/bin/env python3
"""Generate the Cyberpunk 2077 / Samurai electric-guitar shaped theme pack."""

import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent / "themes" / "samurai"


def btn(eid, x, y, w, h, label, cmd, args=None, fill="#1a1116", border="#ff2442", color="#fcee0a", size=10, bind_text=None):
    # Emit button rect + sibling text label so NyxRect always renders crisp text
    rect_el = {
        "element": eid,
        "type": "rect",
        "x": x, "y": y, "w": w, "h": h,
        "radius": 6,
        "fill": fill,
        "stroke": border,
        "borderWidth": 1.5,
        "on": {"click": {"command": cmd, **({"args": args} if args else {})}},
    }
    lbl_el = {
        "element": f"{eid}.lbl",
        "type": "text",
        "x": x + 2, "y": y, "w": w - 4, "h": h,
        "align": "center", "valign": "center",
        "size": size, "weight": 700,
        "family": "Bahnschrift",
        "color": color,
        "letterSpacing": 0.9,
        **({"bind": {"text": bind_text}} if bind_text else {"text": label}),
    }
    return [rect_el, lbl_el]


def main() -> None:
    (ROOT / "interface").mkdir(parents=True, exist_ok=True)
    (ROOT / "assets").mkdir(parents=True, exist_ok=True)

    manifest = {
        "id": "nyx.samurai",
        "name": "Samurai // Chrome Axe",
        "version": "1.2.0",
        "api": "1.1",
        "tier": "standard",
        "entry": "interface/main.theme",
        "description": "A Cyberpunk 2077 & Samurai-inspired electric-guitar shaped deck: sharp headstock with chrome tuning pegs, neon-stringed fretboard carrying a ten-band equalizer, sculpted double-cutaway obsidian/crimson body with a beat-reactive 3D chrome axe centerpiece, amp spectrum, volume dial, opacity & always-on-top controls, ReplayGain, repeat/shuffle/sleep, library refresh and setlist queue.",
        "preview": "assets/preview.png",
    }
    (ROOT / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    # Sculpted horizontal electric guitar silhouette (1680 x 760)
    guitar_body_pts = [
        [690, 292],   # upper neck joint
        [756, 172],   # upper horn inner
        [682, 112],   # upper cutaway point (sharp!)
        [810, 62],    # upper horn sweep
        [1040, 44],   # top bout peak
        [1360, 68],   # rear upper curve
        [1560, 128],  # rear upper point
        [1636, 260],  # tail upper
        [1642, 496],  # tail lower
        [1566, 628],  # rear lower point
        [1350, 694],  # lower bout curve
        [1020, 712],  # lower belly
        [784, 676],   # lower cutaway sweep
        [690, 616],   # lower horn point
        [756, 518],   # lower horn inner
        [690, 448],   # lower neck joint
    ]

    headstock_pts = [
        [28, 300],
        [168, 250],
        [292, 308],
        [292, 434],
        [176, 488],
        [28, 432],
    ]

    shape = [
        {"type": "polygon", "points": headstock_pts},
        {"type": "rect", "x": 276, "y": 308, "w": 438, "h": 140, "radius": 8},
        {"type": "polygon", "points": guitar_body_pts},
        # Chrome tuning pegs protruding from headstock
        {"type": "rect", "x": 74, "y": 236, "w": 22, "h": 54, "radius": 4},
        {"type": "rect", "x": 122, "y": 222, "w": 22, "h": 54, "radius": 4},
        {"type": "rect", "x": 172, "y": 212, "w": 22, "h": 54, "radius": 4},
        {"type": "rect", "x": 74, "y": 444, "w": 22, "h": 54, "radius": 4},
        {"type": "rect", "x": 122, "y": 456, "w": 22, "h": 54, "radius": 4},
        {"type": "rect", "x": 172, "y": 466, "w": 22, "h": 54, "radius": 4},
    ]

    elements = [
        # Draggable full body background hit area
        {
            "element": "drag.bg",
            "type": "rect",
            "x": 28, "y": 44, "w": 1614, "h": 668,
            "fill": "transparent",
            "on": {"drag": {"command": "window.move"}},
        },
        # Tuning pegs (drawn behind headstock plate)
        {"element": "peg.t1", "type": "rect", "x": 74, "y": 236, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},
        {"element": "peg.t2", "type": "rect", "x": 122, "y": 222, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},
        {"element": "peg.t3", "type": "rect", "x": 172, "y": 212, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},
        {"element": "peg.b1", "type": "rect", "x": 74, "y": 444, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},
        {"element": "peg.b2", "type": "rect", "x": 122, "y": 456, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},
        {"element": "peg.b3", "type": "rect", "x": 172, "y": 466, "w": 22, "h": 54, "radius": 4, "fill": "#c7ccd6", "stroke": "#ff2442", "borderWidth": 1},

        # Headstock plate
        {
            "element": "headstock",
            "type": "polygon",
            "x": 0, "y": 0, "w": 320, "h": 520,
            "points": headstock_pts,
            "gradient": {"angle": 90, "stops": [[0, "#120c12"], [0.55, "#260b16"], [1, "#0d0d12"]]},
            "stroke": "#ff2442",
            "borderWidth": 3,
        },
        {"element": "head.logo", "type": "text", "x": 46, "y": 326, "w": 220, "h": 34, "text": "SAMURAI", "color": "#fcee0a", "size": 24, "weight": 800, "family": "Bahnschrift", "letterSpacing": 4.2},
        {"element": "head.sub", "type": "text", "x": 48, "y": 362, "w": 220, "h": 18, "text": "NIGHT CITY // 2077", "color": "#ff2442", "size": 10, "weight": 700, "family": "Bahnschrift", "letterSpacing": 2.1},
        btn("btn.min", 56, 392, 40, 28, "-", "window.minimize", fill="#191016", border="#fcee0a", color="#fcee0a", size=14),
        btn("btn.pin", 104, 392, 56, 28, "PIN", "window.toggleAlwaysOnTop", fill="#191016", border="#00f0ff", color="#00f0ff", size=9,
            bind_text={"component": "window", "field": "alwaysOnTop", "lookup": {"true": "PIN ON", "false": "PIN", "default": "PIN"}}),
        btn("btn.close", 168, 392, 44, 28, "X", "window.close", fill="#3a0814", border="#ff2442", color="#ffffff", size=12),

        # Guitar Neck / Fretboard (holds 10-band EQ!)
        {
            "element": "neck",
            "type": "rect",
            "x": 276, "y": 308, "w": 438, "h": 140,
            "radius": 8,
            "gradient": {"angle": 0, "stops": [[0, "#141016"], [0.5, "#0b090e"], [1, "#180d14"]]},
            "stroke": "#ff2442",
            "borderWidth": 2.5,
        },
        # Neon guitar strings behind EQ
        {"element": "str.1", "type": "rect", "x": 282, "y": 324, "w": 426, "h": 1.5, "fill": "#ff2442", "opacity": 0.45},
        {"element": "str.2", "type": "rect", "x": 282, "y": 348, "w": 426, "h": 1.5, "fill": "#fcee0a", "opacity": 0.35},
        {"element": "str.3", "type": "rect", "x": 282, "y": 374, "w": 426, "h": 1.5, "fill": "#00f0ff", "opacity": 0.35},
        {"element": "str.4", "type": "rect", "x": 282, "y": 400, "w": 426, "h": 1.5, "fill": "#fcee0a", "opacity": 0.35},
        {"element": "str.5", "type": "rect", "x": 282, "y": 426, "w": 426, "h": 1.5, "fill": "#ff2442", "opacity": 0.45},
        # EQ header inside neck
        {"element": "eq.title", "type": "text", "x": 292, "y": 313, "w": 110, "h": 16, "text": "FRET EQ", "color": "#fcee0a", "size": 9, "weight": 700, "family": "Bahnschrift", "letterSpacing": 1.4},
        btn("eq.toggle", 362, 312, 54, 18, "EQ", "equalizer.toggle", fill="#190e14", border="#ff2442", color="#fcee0a", size=7.5,
            bind_text={"component": "equalizer", "field": "enabled", "lookup": {"true": "EQ ON", "false": "EQ OFF", "default": "EQ OFF"}}),
        btn("eq.prev", 422, 312, 22, 18, "<", "equalizer.previousPreset", fill="#190e14", border="#fcee0a", color="#fcee0a", size=8.5),
        {"element": "eq.preset", "type": "text", "x": 448, "y": 312, "w": 86, "h": 18, "align": "center", "valign": "center", "color": "#00f0ff", "size": 8.5, "weight": 700, "family": "Bahnschrift",
         "bind": {"text": {"component": "equalizer", "field": "preset"}}},
        btn("eq.next", 538, 312, 22, 18, ">", "equalizer.nextPreset", fill="#190e14", border="#fcee0a", color="#fcee0a", size=8.5),
        btn("eq.reset", 566, 312, 48, 18, "RESET", "equalizer.reset", fill="#190e14", border="#ff2442", color="#ff7a8f", size=7.5),
        btn("rg.toggle", 620, 312, 48, 18, "RG", "transport.toggleReplayGain", fill="#190e14", border="#00f0ff", color="#00f0ff", size=7.5,
            bind_text={"component": "transport", "field": "replayGain", "lookup": {"true": "RG ON", "false": "RG OFF", "default": "RG ON"}}),

        # Guitar Main Double-Cutaway Body
        {
            "element": "guitar.body",
            "type": "polygon",
            "x": 0, "y": 0, "w": 1680, "h": 760,
            "points": guitar_body_pts,
            "gradient": {"angle": 90, "stops": [[0, "#120c14"], [0.42, "#240712"], [0.78, "#100c14"], [1, "#09080c"]]},
            "stroke": "#ff2442",
            "borderWidth": 3.5,
        },
        # Ambient neon glow & stage embers
        {"element": "glow.core", "type": "glow", "x": 800, "y": 150, "w": 440, "h": 440, "color": "#ff2442", "intensity": 0.42, "animation": "breathe", "animationMs": 4200},
        {"element": "glow.yel", "type": "glow", "x": 1160, "y": 100, "w": 360, "h": 360, "color": "#fcee0a", "intensity": 0.16, "animation": "pulse", "animationMs": 3600},
        {"element": "embers", "type": "particles", "x": 740, "y": 90, "w": 840, "h": 580, "count": 42, "colors": ["#ff2442", "#fcee0a", "#00f0ff"], "sizeMin": 1.2, "sizeMax": 3.2, "direction": "up", "twinkle": True, "glow": True, "seed": 2077,
         "bind": {"speed": {"component": "analysis", "field": "level", "scale": {"from": [0, 1], "to": [14, 92], "clamp": True}}}},

        # Centerpiece: 3D Samurai Chrome Axe GLB inside glowing crimson portal
        {
            "element": "portal.ring",
            "type": "ring",
            "x": 866, "y": 236, "w": 268, "h": 268,
            "thickness": 5, "color": "#fcee0a", "track": "#3a0a16",
            "bind": {"value": {"component": "volume", "field": "level"}},
        },
        {
            "element": "samurai.model3d",
            "type": "model3d",
            "x": 884, "y": 254, "w": 232, "h": 232,
            "src": "assets/samurai_axe.glb",
            "fov": 38, "distance": 3.3, "modelScale": 1.06,
            "tiltX": 18, "bobAmplitude": 0.06, "bobSpeed": 1.5,
            "ambient": 0.95, "lightColor": "#fff3d6",
            "autoFit": True, "interactive": True, "smoothMs": 100,
            "bind": {
                "spinSpeed": {"component": "analysis", "field": "level", "scale": {"from": [0, 1], "to": [16, 120], "clamp": True}},
                "rimColor": {"component": "analysis", "field": "beat", "lookup": {"true": "#fcee0a", "false": "#ff2442", "default": "#ff2442"}},
            },
        },

        # Top Bay: Now Playing + Amp Spectrum + Waveform
        {"element": "bay.top", "type": "rect", "x": 820, "y": 86, "w": 420, "h": 136, "radius": 10, "fill": "#0d0a10", "stroke": "#fcee0a", "borderWidth": 1.5, "opacity": 0.92},
        {"element": "track.title", "type": "text", "x": 838, "y": 96, "w": 300, "h": 26, "color": "#fcee0a", "size": 16, "weight": 800, "family": "Bahnschrift", "elide": True,
         "bind": {"text": {"component": "transport", "field": "track.title"}}},
        {"element": "track.artist", "type": "text", "x": 838, "y": 122, "w": 290, "h": 16, "color": "#ff6a80", "size": 10, "weight": 600, "family": "Bahnschrift", "elide": True,
         "bind": {"text": {"component": "transport", "field": "track.artist"}}},
        {"element": "beat.lamp", "type": "rect", "x": 1196, "y": 102, "w": 22, "h": 22, "radius": 11, "stroke": "#fcee0a", "borderWidth": 1.5,
         "bind": {"fill": {"component": "analysis", "field": "beat", "lookup": {"true": "#fcee0a", "false": "#2b0d15", "default": "#2b0d15"}}}},
        {"element": "amp.spec", "type": "spectrum", "x": 836, "y": 146, "w": 388, "h": 64, "bars": 28, "gap": 3, "color": "#ff2442", "idle": True,
         "bind": {"values": {"component": "analysis", "field": "spectrum"}}},

        # Bottom Bay: Seek, Transport, Volume dial, Opacity slider
        {"element": "bay.bot", "type": "rect", "x": 814, "y": 518, "w": 436, "h": 152, "radius": 10, "fill": "#0d0a10", "stroke": "#ff2442", "borderWidth": 1.5, "opacity": 0.94},
        {"element": "seek.bar", "type": "slider", "x": 834, "y": 534, "w": 396, "h": 22, "min": 0, "track": "#291018", "fill": "#fcee0a", "thumb": True, "live": False,
         "command": {"command": "seek.seekTo"},
         "bind": {"max": {"component": "transport", "field": "durationMs"}, "value": {"component": "transport", "field": "positionMs"}}},
        {"element": "seek.pos", "type": "text", "x": 834, "y": 558, "w": 70, "h": 14, "color": "#00f0ff", "size": 9, "weight": 700, "family": "Consolas", "format": "time",
         "bind": {"text": {"component": "transport", "field": "positionMs"}}},
        {"element": "seek.state", "type": "text", "x": 960, "y": 558, "w": 144, "h": 14, "align": "center", "color": "#fcee0a", "size": 9, "weight": 700, "family": "Bahnschrift",
         "bind": {"text": {"component": "transport", "field": "state"}}},
        {"element": "seek.dur", "type": "text", "x": 1160, "y": 558, "w": 70, "h": 14, "align": "right", "color": "#00f0ff", "size": 9, "weight": 700, "family": "Consolas", "format": "time",
         "bind": {"text": {"component": "transport", "field": "durationMs"}}},

        btn("btn.prev", 834, 582, 58, 36, "PREV", "transport.previous", fill="#1a0d14", border="#ff2442", color="#fcee0a", size=9),
        btn("btn.stop", 898, 582, 54, 36, "STOP", "transport.stop", fill="#1a0d14", border="#ff2442", color="#ff7a8f", size=9),
        btn("btn.play", 958, 578, 86, 44, "PLAY", "transport.toggle", fill="#ff2442", border="#fcee0a", color="#0c090e", size=12,
            bind_text={"component": "transport", "field": "state", "lookup": {"playing": "PAUSE", "default": "PLAY"}}),
        btn("btn.next", 1050, 582, 58, 36, "NEXT", "transport.next", fill="#1a0d14", border="#ff2442", color="#fcee0a", size=9),
        btn("btn.mute", 1114, 582, 54, 36, "MUTE", "volume.setMuted", args={"muted": "@invert"}, fill="#1a0d14", border="#00f0ff", color="#00f0ff", size=8.5,
            bind_text={"component": "volume", "field": "muted", "lookup": {"true": "MUTED", "false": "MUTE", "default": "MUTE"}}),
        {"element": "vol.dial", "type": "dial", "x": 1178, "y": 578, "w": 48, "h": 48, "color": "#fcee0a", "track": "#2c1118", "thickness": 5, "live": True,
         "command": {"command": "volume.setLevel"},
         "bind": {"value": {"component": "volume", "field": "level"}}},

        # Opacity slider + Mode switches
        {"element": "op.lbl", "type": "text", "x": 834, "y": 636, "w": 64, "h": 16, "text": "OPACITY", "color": "#00f0ff", "size": 8, "weight": 700, "family": "Bahnschrift"},
        {"element": "op.slider", "type": "slider", "x": 896, "y": 634, "w": 118, "h": 20, "min": 0.2, "max": 1.0, "track": "#291018", "fill": "#00f0ff", "thumb": True, "live": True,
         "command": {"command": "window.setOpacity"},
         "bind": {"value": {"component": "window", "field": "opacity"}}},
        btn("btn.repeat", 1024, 632, 68, 24, "RPT", "queue.cycleRepeat", fill="#180d14", border="#fcee0a", color="#fcee0a", size=8,
            bind_text={"component": "queue", "field": "repeat", "lookup": {"off": "RPT OFF", "all": "RPT ALL", "one": "RPT ONE", "default": "RPT OFF"}}),
        btn("btn.shuffle", 1098, 632, 68, 24, "SHF", "queue.toggleShuffle", fill="#180d14", border="#ff2442", color="#ff7a8f", size=8,
            bind_text={"component": "queue", "field": "shuffle", "lookup": {"true": "SHF ON", "false": "SHF OFF", "default": "SHF OFF"}}),
        btn("btn.sleep", 1172, 632, 64, 24, "SLP", "transport.cycleSleep", fill="#180d14", border="#00f0ff", color="#00f0ff", size=8,
            bind_text={"component": "transport", "field": "sleep", "lookup": {"0": "SLP OFF", "15": "15M", "30": "30M", "45": "45M", "60": "60M", "default": "SLP"}}),

        # Right Bay: Setlist (Queue) + Wave + Library Scan (tucked cleanly inside guitar bevel)
        {"element": "bay.right", "type": "rect", "x": 1262, "y": 152, "w": 292, "h": 476, "radius": 12, "fill": "#0d0a10", "stroke": "#ff2442", "borderWidth": 2, "opacity": 0.94},
        {"element": "q.title", "type": "text", "x": 1278, "y": 166, "w": 180, "h": 18, "text": "SETLIST // QUEUE", "color": "#fcee0a", "size": 10.5, "weight": 800, "family": "Bahnschrift", "letterSpacing": 1.5},
        {"element": "q.count", "type": "text", "x": 1490, "y": 166, "w": 48, "h": 18, "align": "right", "color": "#00f0ff", "size": 10.5, "weight": 700, "family": "Consolas",
         "bind": {"text": {"component": "queue", "field": "count"}}},
        {
            "element": "queue.list",
            "type": "list",
            "x": 1276, "y": 192, "w": 264, "h": 302,
            "rowHeight": 34,
            "bind": {"items": {"component": "queue", "field": "items"}},
            "template": {
                "type": "rect", "x": 0, "y": 0, "w": 260, "h": 30, "radius": 5, "fill": "#191018", "stroke": "#3c1320", "borderWidth": 1,
                "on": {"click": {"command": "queue.jump", "args": {"index": "@index"}}},
                "children": [
                    {"type": "text", "x": 10, "y": 6, "w": 210, "h": 18, "color": "#fcee0a", "size": 9.5, "weight": 600, "family": "Bahnschrift", "elide": True,
                     "bind": {"text": {"item": "title"}}},
                    {"type": "rect", "x": 228, "y": 4, "w": 24, "h": 22, "radius": 4, "fill": "#300a16", "stroke": "#ff2442", "borderWidth": 1,
                     "on": {"click": {"command": "queue.dequeue", "args": {"index": "@index"}}}},
                    {"type": "text", "x": 228, "y": 4, "w": 24, "h": 22, "text": "x", "align": "center", "valign": "center", "color": "#ff7a8f", "size": 10, "weight": 700},
                ],
            },
        },
        # Wave scope + Scan button
        {"element": "sam.wave", "type": "wave", "x": 1276, "y": 502, "w": 264, "h": 68, "rows": 6, "color": "#ff2442", "colorTop": "#fcee0a", "wire": True, "frequency": 3.4,
         "bind": {"amplitude": {"component": "analysis", "field": "level", "scale": {"from": [0, 1], "to": [0.16, 0.85], "clamp": True}}}},
        btn("btn.lib", 1276, 580, 264, 34, "RESCAN LIBRARY", "library.refresh", fill="#260814", border="#fcee0a", color="#fcee0a", size=10),
    ]

    # Flatten any [rect, label] pairs produced by btn()
    flat = []
    for item in elements:
        if isinstance(item, list):
            flat.extend(item)
        else:
            flat.append(item)
    elements = flat

    # Add 10 vertical EQ band sliders inside the guitar neck
    eq_freqs = ["31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
    for i, label in enumerate(eq_freqs):
        bx = 292 + i * 40
        elements.append({
            "element": f"eq.b{i}",
            "type": "slider",
            "x": bx, "y": 336, "w": 22, "h": 88,
            "orientation": "vertical",
            "min": -12, "max": 12,
            "track": "#291018", "fill": "#ff2442", "thumb": True, "live": True,
            "command": {"command": "equalizer.setBand", "args": {"band": i}},
            "bind": {"value": {"component": "equalizer", "field": "bands", "index": i}},
        })
        elements.append({
            "element": f"eq.lbl.{i}",
            "type": "text",
            "x": bx - 4, "y": 426, "w": 30, "h": 14,
            "align": "center", "text": label, "color": "#fcee0a", "size": 7, "weight": 700, "family": "Consolas",
        })

    doc = {
        "api": "1.1",
        "document": "main",
        "window": {
            "size": [1680, 760],
            "title": "Nyx - Samurai // Chrome Axe",
            "frameless": True,
            "transparent": True,
            "background": "transparent",
            "shape": shape,
        },
        "slots": {
            "transport": ["btn.prev", "btn.stop", "btn.play", "btn.next"],
            "volume": ["vol.dial", "btn.mute"],
            "seek": ["seek.bar"],
            "queue": ["queue.list"],
            "library": ["btn.lib"],
            "window": ["btn.min", "btn.pin", "btn.close"],
        },
        "elements": elements,
    }

    (ROOT / "interface" / "main.theme").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {ROOT}")


if __name__ == "__main__":
    main()
