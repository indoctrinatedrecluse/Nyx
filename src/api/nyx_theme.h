#pragma once

// Nyx theme contract, api 1.0 (standard tier).
//
// A theme pack is a directory (or the extracted contents of a .nyx ZIP):
//
//   manifest.json          id, name, version, api range, tier, entry, slots, preview
//   interface/main.theme   window geometry, slot map, element tree
//   interface/*.theme      optional part documents referenced with "type": "part"
//   assets/...             images used by "image" elements (no code)
//
// Everything a standard-tier pack contains is plain text or inert assets. The
// host validates the whole pack before any of it is instantiated; a rejected
// pack never replaces the theme that is currently on screen, and every error
// carries a file and line (project brief, sections 3.2, 3.3 and 3.6).
//
// Interface document (interface/main.theme):
//
//   {
//     "api": "1.0",
//     "document": "main",
//     "window": { "size": [1100, 640], "title": "My Deck", "frameless": true,
//                 "transparent": true, "background": "#0f141b" },
//     "slots": { "library": "absent",
//                "transport": ["btn.prev", "btn.play", "btn.next"] },
//     "elements": [
//       { "element": "vu", "type": "ring", "x": 40, "y": 30, "w": 180, "h": 180,
//         "thickness": 10, "color": "#ffb347", "track": "#2a2419",
//         "bind": { "value": { "component": "volume", "field": "level" } } },
//       { "element": "btn.play", "type": "rect", "x": 200, "y": 420, "w": 96, "h": 56,
//         "fill": "#ffb347", "radius": 8,
//         "on": { "click": { "command": "transport.toggle" } } },
//       { "element": "spec", "type": "spectrum", "x": 400, "y": 30, "w": 320, "h": 120,
//         "bars": 28, "color": "#4fd1c5",
//         "bind": { "values": { "component": "analysis", "field": "spectrum" } },
//         "when": { "component": "analysis", "available": true,
//                   "else": { "bars": 28, "color": "#2b4a4e" } } }
//     ]
//   }
//
// Every element outside a list template needs a unique "element" id
// (letters, digits, dot, dash, underscore). Boxes use x/y/w/h; "rotation" and
// "scale" apply to box types and "opacity"/"visible" to all types. Colours
// are plain "#rrggbb" strings (or "transparent"); groups and rects accept a
// linear gradient { "angle": 0 | 90, "stops": [[pos, color], ...] } (0 is
// top-to-bottom, 90 is left-to-right, two to four stops). The window
// background is a single colour.
//
// Bindings name a component and a field from the catalogue in section 3.1 of
// the brief; the host resolves every one at load time. Optional "scale"
// ({ "from": [a, b], "to": [c, d], "clamp": bool }) linearly remaps numeric
// fields and "lookup" ({ "playing": "#ffb347", "default": "#553311" }) maps
// exact values to a presentation value; the two are mutually exclusive and a
// lookup that produces a colour needs a "default". Elements inside a list
// template bind with { "item": "title" } instead of a component field. A
// property set both statically and in "bind" is an error.
//
// "when" is element-scoped: when the condition on a component's availability
// differs from the declared "available", the loader merges the object under
// "else" over the element (shallow property overrides). A binding to a field
// of an unavailable component is replaced by a neutral constant and noted in
// the load report.
//
// "on" maps discrete events (click, press, release, drag; rect, text, image
// and group only) to catalogue commands. "drag" only accepts window.move and
// cannot be combined with "press". Slider and dial fire their "command" when
// released, or while dragging with "live": true. Argument values may be
// literals or tokens: "@invert" (logical not of the owning component's
// boolean field of the same name, e.g. volume.setMuted), "@index" (list row
// index) and "@item.<field>" (list row field). The current control value is
// never passed as a token; it travels with the control's own command.
//
// "animation" names a looping preset driven on rect, text, image, group, ring
// and dial: spin (rotation), pulse or flicker (opacity), breathe (scale);
// "animationMs" sets one period.
//
// Slots (transport, volume, seek, queue, library, window) are the operations a
// user must always reach. A slot mapped to element ids is filled by the theme.
// A slot marked "absent" (in the manifest or the interface) is left out on
// purpose. Any other slot is substituted by the built-in fallback dock, and
// the substitution is recorded in the load report.

#include <cstdint>

namespace nyx::theme_api {

inline constexpr std::uint32_t kApiMajor = 1;
inline constexpr std::uint32_t kApiMinor = 0;

inline constexpr const char* kTierStandard = "standard";
inline constexpr const char* kManifestFile = "manifest.json";
inline constexpr const char* kDefaultEntry = "interface/main.theme";

// Functional slots, in the order the fallback dock places them.
inline constexpr const char* kSlotTransport = "transport";
inline constexpr const char* kSlotVolume = "volume";
inline constexpr const char* kSlotSeek = "seek";
inline constexpr const char* kSlotQueue = "queue";
inline constexpr const char* kSlotLibrary = "library";
inline constexpr const char* kSlotWindow = "window";

// Standard-tier primitives (the whole vocabulary; anything else is a load
// error rather than a silent extension point).
//   group    container: children[], fill or gradient, radius, stroke, borderWidth, clip
//   rect     box: fill or gradient, radius, stroke, borderWidth
//   text     label: text, size, color, weight, family, align, valign, elide,
//            letterSpacing, format ("time" renders a numeric duration as
//            m:ss, or h:mm:ss past an hour)
//   image    asset: src (under assets/), fit
//   slider   linear control: min/max/value bindings, command, orientation,
//            track, fill or gradient, thumb
//   ring     circular gauge: value binding, startAngle, sweep, thickness,
//            color, track, cap
//   dial     rotary control: ring plus vertical drag, command, live, smooth
//   spectrum bar visualiser: bars, gap, color, idle; values binding
//            (analysis.spectrum) or idle motion
//   list     repeating rows: rowHeight, items binding, template (one element)
//   part     include another interface/*.theme document at x/y/w/h
inline constexpr const char* kTypeGroup = "group";
inline constexpr const char* kTypeRect = "rect";
inline constexpr const char* kTypeText = "text";
inline constexpr const char* kTypeImage = "image";
inline constexpr const char* kTypeSlider = "slider";
inline constexpr const char* kTypeRing = "ring";
inline constexpr const char* kTypeDial = "dial";
inline constexpr const char* kTypeSpectrum = "spectrum";
inline constexpr const char* kTypeList = "list";
inline constexpr const char* kTypePart = "part";

}  // namespace nyx::theme_api
