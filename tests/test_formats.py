"""Runtime tests for nyx-core: formats, DSP/EQ, analysis, queue modes, hardening.

Uses the committed audio fixtures under tests/fixtures:
  formats/  WAV, FLAC, MP3, Ogg Vorbis, Ogg Opus and MP4/AAC (AAC-LC) tones
            (3.2 s, 440 Hz; the first five carry "Format Band" tags; the M4A
            was produced from an untagged tone with the Windows M4A encoder)
  bad/      truncated, empty, fake, foreign-codec and non-ASCII files
"""
import math
import os
import shutil
import time

from nyx_harness import (CORE_VERSION, CONTRACT, Checker, CoreProcess, FIXTURES, connect,
                         unique_pipe)


def close(a, b, tol):
    return a is not None and abs(a - b) <= tol


def main():
    checker = Checker("core formats and listing")
    check = checker.check
    pipe = unique_pipe("formats")
    pipe_bad = unique_pipe("formats-bad")
    cores = []
    settings_dirs = []

    core = CoreProcess(FIXTURES / "formats", pipe)
    cores.append(core)
    settings_dirs.append(core.settings_dir)
    if not core.wait_log("tracks from", 8):
        check("core starts on the formats fixture folder", False, core.lines)
        core.stop()
        return checker.finish()
    check("core starts with 6 format fixtures", any("6 tracks" in l for l in core.lines), core.lines)

    c = connect(pipe)
    if not check("pipe client attaches", c is not None):
        core.stop()
        return checker.finish()

    hello = c.wait(lambda m: m.get("t") == "hello")
    check("hello reports contract %s / core %s" % (CONTRACT, CORE_VERSION),
          hello is not None and hello.get("contract") == CONTRACT
          and hello.get("core") == CORE_VERSION, hello)

    lib = c.wait(lambda m: m.get("t") == "library")
    expected = [
        ("Wav Tone", "Format Band"),
        ("Flac Tone", "Format Band"),
        ("Mp3 Tone", "Format Band"),
        ("Vorbis Tone", "Format Band"),
        ("Opus Tone", "Format Band"),
        ("06 - Mp4 Tone", ""),  # untagged M4A falls back to the file stem
    ]
    expected_titles = [t for t, _ in expected]
    check("library has 6 tracks", lib is not None and len(lib["items"]) == 6,
          [t["title"] for t in lib["items"]] if lib else None)
    if lib:
        titles = [t["title"] for t in lib["items"]]
        check("TagLib reads title for every format", titles == expected_titles, titles)
        artists = [t["artist"] for t in lib["items"]]
        check("TagLib reads artist for tagged formats",
              artists == [a for _, a in expected], artists)
        durs = [t["durationMs"] for t in lib["items"]]
        check("TagLib reports duration ~3200ms for every format",
              all(abs(d - 3200) <= 250 for d in durs), durs)

    queue = c.wait(lambda m: m.get("t") == "queue")
    check("queue seeded with 6 items",
          queue is not None and len(queue["items"]) == 6 and queue["index"] == -1,
          queue.get("index") if queue else None)

    # ---- per-format playback + analysis ------------------------------------
    for i, title in enumerate(expected_titles):
        t0 = time.time()
        c.send("queue.playIndex", value=i)
        s = c.wait_state(state="playing", queueIndex=i, timeout=3, since=t0)
        ok_open = s is not None and s.get("track") and s["track"]["title"] == title
        check("[%s] opens and plays" % title, ok_open,
              s.get("track") if s else core.lines[-3:])
        if not ok_open:
            continue
        time.sleep(0.75)
        s2 = c.latest("state")
        check("[%s] position advances" % title, s2 is not None and s2["positionMs"] > 300,
              s2["positionMs"] if s2 else None)
        check("[%s] decoded duration ~3200ms" % title,
              s2 is not None and abs(s2["durationMs"] - 3200) <= 250,
              s2["durationMs"] if s2 else None)

        an = c.wait(lambda m: m.get("t") == "analysis" and m.get("level", 0) > 0.05,
                    timeout=2, since=t0)
        if an is None:
            an = c.wait(lambda m: m.get("t") == "analysis", timeout=0.5, since=t0)
        shape_ok = (an is not None and len(an.get("spectrum", [])) == 16
                    and len(an.get("waveform", [])) == 48 and isinstance(an.get("beat"), bool)
                    and 0.0 <= an.get("level", -1) <= 1.0)
        check("[%s] analysis frame shape (16/1/beat/48) valid" % title, shape_ok,
              (len(an.get("spectrum", [])) if an else None))
        if an is not None:
            check("[%s] 440Hz energy shows in spectrum" % title,
                  max(an["spectrum"]) > 0.15,
                  dict(peak=max(an["spectrum"]), level=an["level"]))
            check("[%s] level above noise floor" % title, an["level"] > 0.05, an["level"])
            check("[%s] waveform non-zero" % title,
                  max(abs(v) for v in an["waveform"]) > 0.01,
                  max(abs(v) for v in an["waveform"]))

        c.send("seek.to", value=1800)
        time.sleep(0.25)
        s3 = c.latest("state")
        check("[%s] seek.to 1800 lands near 1800ms" % title,
              s3 is not None and 1550 <= s3["positionMs"] <= 2500,
              s3["positionMs"] if s3 else None)
        c.send("seek.by", value=-900)
        time.sleep(0.2)
        s4 = c.latest("state")
        check("[%s] seek.by -900 lands lower" % title,
              s4 is not None and s4["positionMs"] < (s3["positionMs"] if s3 else 0),
              s4["positionMs"] if s4 else None)
        c.send("transport.stop")
        c.wait_state(state="stopped", timeout=2)

    # ---- repeat cycle + repeat one + repeat all ----------------------------
    s = c.latest("state")
    check("repeat starts off", s is not None and s["repeat"] == "off", s["repeat"] if s else None)
    for expect in ("all", "one", "off"):
        t0 = time.time()
        c.send("queue.cycleRepeat")
        s = c.wait(lambda m, e=expect: m.get("t") == "state" and m.get("repeat") == e,
                   timeout=2, since=t0)
        check("cycleRepeat -> %s" % expect, s is not None and s["repeat"] == expect,
              s["repeat"] if s else None)

    c.send("queue.cycleRepeat")  # all
    c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "all", timeout=2)
    t0 = time.time()
    c.send("queue.cycleRepeat")  # one
    s = c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "one", timeout=2, since=t0)
    check("repeat set to one", s is not None and s["repeat"] == "one", s["repeat"] if s else None)
    t0 = time.time()
    c.send("queue.playIndex", value=0)
    c.wait_state(state="playing", queueIndex=0, timeout=3, since=t0)
    time.sleep(0.35)
    c.send("seek.to", value=2950)
    replayed = False
    saw_near_end = False
    deadline = time.time() + 3.0
    while time.time() < deadline:
        st = c.latest("state")
        if st and st["state"] == "playing" and st["queueIndex"] == 0:
            if st["positionMs"] >= 2500:
                saw_near_end = True
            elif saw_near_end and st["positionMs"] < 1500:
                replayed = True
                break
        time.sleep(0.03)
    check("repeat one replays the same track at end", saw_near_end and replayed,
          (saw_near_end, replayed, c.latest("state")["positionMs"] if c.latest("state") else None))
    c.send("transport.stop")
    c.wait_state(state="stopped", timeout=2)

    t0 = time.time()
    c.send("queue.cycleRepeat")  # one -> off
    c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "off", timeout=2, since=t0)
    t0 = time.time()
    c.send("queue.cycleRepeat")  # off -> all
    s = c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "all", timeout=2, since=t0)
    check("repeat set to all", s is not None and s["repeat"] == "all", s["repeat"] if s else None)
    t0 = time.time()
    c.send("queue.playIndex", value=len(expected_titles) - 1)
    c.wait_state(state="playing", queueIndex=len(expected_titles) - 1, timeout=3, since=t0)
    time.sleep(0.2)
    t0 = time.time()
    c.send("seek.to", value=3000)
    s = c.wait_state(state="playing", queueIndex=0, timeout=3, since=t0)
    check("repeat all wraps last track to first",
          s is not None and s["track"] is not None and s["track"]["title"] == "Wav Tone",
          s["track"]["title"] if s and s.get("track") else None)
    c.send("transport.stop")
    c.wait_state(state="stopped", timeout=2)
    c.send("queue.cycleRepeat")  # all -> one
    c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "one", timeout=2)
    t0 = time.time()
    c.send("queue.cycleRepeat")  # one -> off
    s = c.wait(lambda m: m.get("t") == "state" and m.get("repeat") == "off", timeout=2, since=t0)
    check("repeat back to off", s is not None and s["repeat"] == "off", s["repeat"] if s else None)

    # ---- shuffle -----------------------------------------------------------
    t0 = time.time()
    c.send("queue.toggleShuffle")
    s = c.wait_state(shuffle=True, timeout=2, since=t0)
    check("toggleShuffle -> true", s is not None, s.get("shuffle") if s else None)
    t0 = time.time()
    c.send("queue.playIndex", value=2)
    s = c.wait_state(state="playing", queueIndex=2, timeout=3, since=t0)
    check("play works with shuffle on",
          s is not None and s["track"]["title"] == "Mp3 Tone",
          s["track"]["title"] if s and s.get("track") else None)
    t0 = time.time()
    c.send("transport.next")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("state") == "playing"
               and m.get("queueIndex") != 2, timeout=2, since=t0)
    check("next with shuffle on moves to another track",
          s is not None and s.get("queueIndex") != 2, s.get("queueIndex") if s else None)
    t0 = time.time()
    c.send("queue.toggleShuffle")
    s = c.wait_state(shuffle=False, timeout=2, since=t0)
    check("toggleShuffle -> false", s is not None, s.get("shuffle") if s else None)
    c.send("transport.stop")
    c.wait_state(state="stopped", timeout=2)

    # ---- sleep timer -------------------------------------------------------
    s = c.latest("state")
    check("sleep starts at 0", s is not None and s["sleep"] == 0 and s["sleepRemainingMs"] == 0,
          (s["sleep"], s["sleepRemainingMs"]) if s else None)
    for minutes in (15, 30, 45, 60, 0):
        t0 = time.time()
        c.send("transport.cycleSleep")
        s = c.wait(lambda m, mm=minutes: m.get("t") == "state" and m.get("sleep") == mm,
                   timeout=2, since=t0)
        if minutes > 0:
            ok = (s is not None and s["sleepRemainingMs"] > (minutes - 1) * 60000
                  and s["sleepRemainingMs"] <= minutes * 60000)
        else:
            ok = s is not None and s["sleepRemainingMs"] == 0
        check("cycleSleep -> %d min" % minutes, ok,
              (s["sleep"], s["sleepRemainingMs"]) if s else None)
    t0 = time.time()
    c.send("transport.cycleSleep")  # 15
    s1 = c.wait(lambda m: m.get("t") == "state" and m.get("sleep") == 15, timeout=2, since=t0)
    time.sleep(0.6)
    s2 = c.latest("state")
    check("sleepRemainingMs counts down", s1 is not None and s2 is not None
          and s2["sleepRemainingMs"] < s1["sleepRemainingMs"]
          and s1["sleepRemainingMs"] - s2["sleepRemainingMs"] >= 300,
          (s1["sleepRemainingMs"], s2["sleepRemainingMs"]) if (s1 and s2) else None)
    for _ in range(4):
        c.send("transport.cycleSleep")
    c.wait_state(sleep=0, timeout=2)

    # ---- equalizer ---------------------------------------------------------
    s = c.latest("state")
    check("equalizer defaults: disabled, Flat, 0 preamp, 0 balance",
          s is not None and s["eqEnabled"] is False and s["eqPreset"] == "Flat"
          and abs(s["eqPreamp"]) < 0.01 and abs(s["eqBalance"]) < 0.001
          and all(abs(b) < 0.01 for b in s["eqBands"]),
          (s["eqEnabled"], s["eqPreset"], s["eqPreamp"], s["eqBalance"]) if s else None)

    t0 = time.time()
    c.send("equalizer.toggle")
    s = c.wait_state(eqEnabled=True, timeout=2, since=t0)
    check("equalizer.toggle -> enabled", s is not None)

    t0 = time.time()
    c.send("equalizer.setBand", band=3, value=4.5)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBands"][3] - 4.5) < 0.01,
               timeout=2, since=t0)
    check("setBand 3 = +4.5 dB", s is not None and s["eqPreset"] == "Custom",
          (s["eqBands"] if s else None, s["eqPreset"] if s else None))

    t0 = time.time()
    c.send("equalizer.setBand", band=3, value=99)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBands"][3] - 12.0) < 0.01,
               timeout=2, since=t0)
    check("setBand clamps to +12 dB", s is not None, s["eqBands"][3] if s else None)

    t0 = time.time()
    c.send("equalizer.setBand", band=3, value=-99)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBands"][3] + 12.0) < 0.01,
               timeout=2, since=t0)
    check("setBand clamps to -12 dB", s is not None, s["eqBands"][3] if s else None)

    c.send("equalizer.setBand", band=99, value=5)
    time.sleep(0.25)
    s = c.latest("state")
    check("invalid band index ignored", s is not None and abs(s["eqBands"][3] + 12.0) < 0.01)

    t0 = time.time()
    c.send("equalizer.setBand", band=0, value=2.5)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBands"][0] - 2.5) < 0.01,
               timeout=2, since=t0)
    check("setBand 0 = +2.5 dB (index 0 valid)", s is not None, s["eqBands"][0] if s else None)

    t0 = time.time()
    c.send("equalizer.setPreamp", value=-3.0)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqPreamp"] + 3.0) < 0.01,
               timeout=2, since=t0)
    check("setPreamp -3 dB", s is not None, s["eqPreamp"] if s else None)

    t0 = time.time()
    c.send("equalizer.setPreamp", value=50)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqPreamp"] - 12.0) < 0.01,
               timeout=2, since=t0)
    check("setPreamp clamps to +12 dB", s is not None, s["eqPreamp"] if s else None)

    t0 = time.time()
    c.send("equalizer.setBalance", value=0.4)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBalance"] - 0.4) < 0.002,
               timeout=2, since=t0)
    check("setBalance 0.4", s is not None, s["eqBalance"] if s else None)

    t0 = time.time()
    c.send("equalizer.setBalance", value=-5)
    s = c.wait(lambda m: m.get("t") == "state" and abs(m["eqBalance"] + 1.0) < 0.002,
               timeout=2, since=t0)
    check("setBalance clamps to -1", s is not None, s["eqBalance"] if s else None)

    t0 = time.time()
    c.send("equalizer.nextPreset")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("eqPreset") == "Flat",
               timeout=2, since=t0)
    check("nextPreset from Custom -> Flat", s is not None and all(abs(b) < 0.01 for b in s["eqBands"]),
          s["eqPreset"] if s else None)

    t0 = time.time()
    c.send("equalizer.nextPreset")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("eqPreset") == "Rock",
               timeout=2, since=t0)
    check("nextPreset -> Rock with expected curve",
          s is not None and s["eqBands"] == [5.0, 4.0, 3.0, 1.0, -1.0, -2.0, -1.0, 1.0, 3.0, 4.0],
          s["eqBands"] if s else None)

    t0 = time.time()
    c.send("equalizer.previousPreset")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("eqPreset") == "Flat",
               timeout=2, since=t0)
    check("previousPreset -> Flat", s is not None, s["eqPreset"] if s else None)

    t0 = time.time()
    c.send("equalizer.previousPreset")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("eqPreset") == "Loudness",
               timeout=2, since=t0)
    check("previousPreset wraps to Loudness",
          s is not None and s["eqBands"] == [6.0, 4.0, 1.0, 0.0, -1.0, 0.0, 1.0, 3.0, 5.0, 6.0],
          s["eqBands"] if s else None)

    t0 = time.time()
    c.send("equalizer.reset")
    s = c.wait(lambda m: m.get("t") == "state" and m.get("eqPreset") == "Flat"
               and abs(m["eqPreamp"]) < 0.01 and abs(m["eqBalance"]) < 0.002
               and all(abs(b) < 0.01 for b in m["eqBands"]), timeout=2, since=t0)
    check("equalizer.reset restores Flat/0/0", s is not None,
          (s["eqPreset"], s["eqPreamp"], s["eqBalance"]) if s else None)

    c.send("equalizer.setBand", band=4, value=6)
    c.send("equalizer.setBand", band=5, value=6)
    t0 = time.time()
    c.send("queue.playIndex", value=1)
    c.wait_state(state="playing", queueIndex=1, timeout=3, since=t0)
    time.sleep(0.8)
    s = c.latest("state")
    check("playback stable with EQ on and gains set", core.alive() and s is not None
          and s["state"] == "playing" and s["positionMs"] > 300,
          (s["positionMs"], s["eqEnabled"]) if s else None)
    c.send("equalizer.reset")
    c.send("equalizer.toggle")
    c.wait_state(eqEnabled=False, timeout=2)
    c.send("transport.stop")
    c.wait_state(state="stopped", timeout=2)

    # ---- queue remove ------------------------------------------------------
    t0 = time.time()
    c.send("library.refresh")
    lib2 = c.wait(lambda m: m.get("t") == "library", timeout=2, since=t0)
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 6,
                   timeout=2, since=t0)
    check("library.refresh reseeds the queue of 6", lib2 is not None and queue is not None,
          len(queue["items"]) if queue else None)

    t0 = time.time()
    c.send("queue.playIndex", value=1)  # Flac Tone
    c.wait_state(state="playing", queueIndex=1, timeout=3, since=t0)
    t0 = time.time()
    c.send("queue.remove", value=0)
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 5,
                   timeout=2, since=t0)
    s = c.wait_state(queueIndex=0, timeout=2, since=t0)
    check("remove index before current shifts index down",
          queue is not None and s is not None and s["state"] == "playing"
          and s["track"]["title"] == "Flac Tone"
          and [t["title"] for t in queue["items"]]
          == ["Flac Tone", "Mp3 Tone", "Vorbis Tone", "Opus Tone", "06 - Mp4 Tone"],
          [t["title"] for t in queue["items"]] if queue else None)

    t0 = time.time()
    c.send("queue.remove", value=0)  # remove currently playing track
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 4,
                   timeout=2, since=t0)
    s = c.wait(lambda m: m.get("t") == "state" and m.get("state") == "playing"
               and m.get("queueIndex") == 0 and m.get("track")
               and m["track"]["title"] == "Mp3 Tone", timeout=2, since=t0)
    check("remove current advances playback to successor", queue is not None and s is not None,
          s["track"]["title"] if s and s.get("track") else None)

    c.send("queue.remove", value=99)  # out of range ignored
    time.sleep(0.3)
    queue_after = c.latest("queue")
    check("remove out-of-range ignored",
          core.alive() and queue_after is not None and len(queue_after["items"]) == 4,
          len(queue_after["items"]) if queue_after else None)

    c.send("transport.stop")
    c.wait_state(state="stopped", timeout=2)
    t0 = time.time()
    c.send("queue.remove", value=3)  # remove tail while stopped
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 3,
                   timeout=2, since=t0)
    check("remove tail while stopped leaves selection",
          queue is not None and queue["index"] == 0,
          (queue.get("index"), len(queue["items"])) if queue else None)

    t0 = time.time()
    c.send("queue.remove", value=0)  # remove selected while stopped
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 2,
                   timeout=2, since=t0)
    check("remove selected while stopped clears index",
          queue is not None and queue["index"] == -1, queue.get("index") if queue else None)

    t0 = time.time()
    c.send("queue.playIndex", value=0)
    s = c.wait_state(state="playing", queueIndex=0, timeout=3, since=t0)
    check("remaining track plays after removals",
          s is not None and s["track"]["title"] == "Vorbis Tone",
          s["track"]["title"] if s and s.get("track") else None)

    t0 = time.time()
    c.send("queue.remove", value=0)  # remove current, successor remains
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 1,
                   timeout=2, since=t0)
    s = c.wait(lambda m: m.get("t") == "state" and m.get("state") == "playing"
               and m.get("track") and m["track"]["title"] == "Opus Tone", timeout=2, since=t0)
    check("removing current with successor remaining advances to it",
          queue is not None and s is not None,
          (queue.get("index") if queue else None, s.get("track", {}).get("title") if s else None))

    t0 = time.time()
    c.send("queue.remove", value=0)  # remove the last remaining track while playing
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 0,
                   timeout=2, since=t0)
    s = c.wait_state(state="stopped", timeout=2, since=t0)
    check("removing last track stops playback and empties queue",
          queue is not None and s is not None and queue["index"] == -1 and s["track"] is None,
          (queue.get("index") if queue else None, s.get("state") if s else None))

    t0 = time.time()
    c.send("library.refresh")
    lib3 = c.wait(lambda m: m.get("t") == "library", timeout=2, since=t0)
    queue = c.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 6,
                   timeout=2, since=t0)
    check("library.refresh restores full library", lib3 is not None and queue is not None)

    c.close()
    core.stop()

    # ---- hardening against corrupt files and malformed commands -------------
    core2 = CoreProcess(FIXTURES / "bad", pipe_bad)
    cores.append(core2)
    settings_dirs.append(core2.settings_dir)
    if not core2.wait_log("tracks from", 8):
        check("hardened core starts on corrupt folder", False, core2.lines[-5:])
    else:
        check("hardened core starts on corrupt folder", True)
        c2 = connect(pipe_bad)
        if c2 is None:
            check("pipe client attached (bad core)", False)
        else:
            lib = c2.wait(lambda m: m.get("t") == "library")
            names = [os.path.basename(t["path"]) for t in lib["items"]] if lib else []
            check("indexes only sniff-valid supported files (7 of 10)",
                  lib is not None and len(names) == 7, names)
            check("garbage/empty/foreign Ogg skipped",
                  not any(n.startswith(("07 ", "08 ", "09 ")) for n in names), names)
            check("non-ASCII filename indexed", any("code.flac" in n for n in names), names)
            if lib:
                index = {os.path.basename(t["path"]): i for i, t in enumerate(lib["items"])}
                good_i = index.get("01 good.wav")
                t0 = time.time()
                c2.send("queue.playIndex", value=good_i if good_i is not None else 0)
                s = c2.wait_state(state="playing", timeout=3, since=t0)
                time.sleep(0.6)
                st = c2.latest("state")
                check("good file still plays in corrupt folder",
                      s is not None and st is not None and st["positionMs"] > 250,
                      st["positionMs"] if st else None)
                c2.send("transport.stop")
                c2.wait_state(state="stopped", timeout=2)

                outcome = {}
                for name, i in index.items():
                    t0 = time.time()
                    c2.send("queue.playIndex", value=i)
                    time.sleep(0.9)
                    st = c2.latest("state")
                    outcome[name] = (st.get("state") if st else None,
                                     st.get("positionMs") if st else None)
                    if not core2.alive():
                        break
                    c2.send("transport.stop")
                    time.sleep(0.15)
                check("core survives attempting every corrupt/truncated file", core2.alive(),
                      outcome)
                check("corrupt attempts do not wedge the state machine",
                      outcome.get("01 good.wav", (None,))[0] == "playing", outcome)

            # malformed command burst
            stamp = time.time()
            for line in [
                "not json at all",
                "{}",
                '{"t":"cmd"}',
                '{"t":"cmd","name":"bogus.command"}',
                '{"t":"cmd","name":"equalizer.setBand","value":3}',
                '{"t":"cmd","name":"equalizer.setBand","band":99,"value":5}',
                '{"t":"cmd","name":"seek.to","value":-999999}',
                '{"t":"cmd","name":"queue.playIndex","value":999}',
                '{"t":"cmd","name":"queue.remove","value":-3}',
                '{"t":"cmd","name":"volume.set","value":99}',
                '{"t":"cmd","name":"library.scan"}',
                '{"t":"cmd","name":"seek.by","value":1e309}',
                '{"t":"cmd","name":"transport.sleep"}',
                '\x00\x01\x02',
            ]:
                c2.send_raw(line)
            time.sleep(0.5)
            after = [m for ts, m in c2.snapshot() if ts > stamp and m.get("t") == "state"]
            check("core survives malformed command burst", core2.alive() and len(after) >= 2,
                  len(after))
            t0 = time.time()
            c2.send("library.refresh")
            lib_r = c2.wait(lambda m: m.get("t") == "library", timeout=3, since=t0)
            check("core responsive after fuzzing (library.refresh)",
                  lib_r is not None and len(lib_r["items"]) == 7,
                  len(lib_r["items"]) if lib_r else None)
            c2.send("volume.set", value=42)
            s = c2.wait(lambda m: m.get("t") == "state" and m.get("volume") is not None
                        and 0.0 <= m["volume"] <= 1.0, timeout=2, since=t0)
            check("volume stays within 0..1 after out-of-range set", s is not None,
                  s.get("volume") if s else None)
            c2.close()
    core2.stop()

    for proc in cores:
        proc.stop()
    for path in settings_dirs:
        shutil.rmtree(path, ignore_errors=True)
    return checker.finish()


if __name__ == "__main__":
    raise SystemExit(main())
