"""Contract 0.4 tests: notices, queue mutations, playlists, persistence, outputs.

Starts nyx-core on the formats fixture folder with a private pipe and an
isolated settings directory, drives it over the pipe, restarts it with the
same settings directory and checks that volume, repeat, ReplayGain, the
equalizer, playlists and the queue/selection are restored without auto-play.
"""
import shutil
import time

from nyx_harness import (CORE_VERSION, CONTRACT, Checker, CoreProcess, FIXTURES, connect,
                         unique_pipe)


def main():
    checker = Checker("contract 0.4")
    pipe = unique_pipe("contract")
    settings = None

    core = CoreProcess(FIXTURES / "formats", pipe)
    settings = core.settings_dir
    if not checker.check("core starts and indexes tracks", core.wait_log("tracks from", 8),
                         core.lines):
        core.stop()
        return checker.finish()
    client = connect(pipe)
    if not checker.check("pipe client attaches", client is not None):
        core.stop()
        return checker.finish()

    hello = client.wait(lambda m: m.get("t") == "hello")
    checker.check("hello reports contract %s / core %s" % (CONTRACT, CORE_VERSION),
                  hello is not None and hello.get("contract") == CONTRACT
                  and hello.get("core") == CORE_VERSION, hello)
    lib = client.wait(lambda m: m.get("t") == "library")
    checker.check("library snapshot has 6 tracks",
                  lib is not None and len(lib.get("items", [])) == 6,
                  len(lib.get("items", [])) if lib else None)
    playlists = client.wait(lambda m: m.get("t") == "playlists")
    checker.check("initial playlists snapshot is empty",
                  playlists is not None and playlists.get("active") == -1
                  and playlists.get("items") == [], playlists)
    outputs = client.wait(lambda m: m.get("t") == "outputs")
    checker.check("initial outputs snapshot lists a current device",
                  outputs is not None and bool(outputs.get("current"))
                  and len(outputs.get("items", [])) >= 1, outputs)
    state = client.latest("state")
    checker.check("state carries replayGain", state is not None and state.get("replayGain") is True,
                  state and state.get("replayGain"))

    # Error notices for bad commands: unknown command, missing argument, bad device.
    t0 = time.time()
    client.send("nope.unknown")
    notice = client.wait(lambda m: m.get("t") == "notice" and m.get("level") == "error"
                         and "unknown command" in m.get("message", ""), 2, t0)
    checker.check("unknown command answered with an error notice", notice is not None, notice)
    t0 = time.time()
    client.send("seek.to")
    notice = client.wait(lambda m: m.get("t") == "notice" and "seek.to" in m.get("message", ""),
                         2, t0)
    checker.check("missing command value answered with an error notice", notice is not None, notice)
    t0 = time.time()
    client.send("audio.select", text="No Such Output Device")
    notice = client.wait(lambda m: m.get("t") == "notice"
                         and "output device" in m.get("message", "").lower(), 2, t0)
    checker.check("unknown output device answered with an error notice", notice is not None, notice)

    # Queue enqueue / reorder.
    items = lib["items"]
    t0 = time.time()
    client.send("queue.enqueue", value=items[0]["id"])
    queue = client.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 7, 2, t0)
    checker.check("queue.enqueue appends a track",
                  queue is not None and queue["items"][-1]["id"] == items[0]["id"],
                  queue and [i["id"] for i in queue["items"]])
    before = [i["id"] for i in queue["items"]] if queue else []
    t0 = time.time()
    client.send("queue.reorder", **{"from": 6, "to": 0})
    reordered = client.wait(lambda m: m.get("t") == "queue" and m.get("items")
                            and m["items"][0]["id"] == items[0]["id"], 2, t0)
    checker.check("queue.reorder moves a row",
                  reordered is not None and [i["id"] for i in reordered["items"]][1:] == before[:6],
                  reordered and [i["id"] for i in reordered["items"]])

    # Playlists: create, add, play.
    t0 = time.time()
    client.send("playlist.create", text="Road Trip")
    lists = client.wait(lambda m: m.get("t") == "playlists" and len(m.get("items", [])) == 1,
                        2, t0)
    checker.check("playlist.create creates and activates a list",
                  lists is not None and lists["items"][0]["name"] == "Road Trip"
                  and lists["active"] == 0, lists)
    t0 = time.time()
    client.send("playlist.add", value=items[1]["id"])
    lists = client.wait(lambda m: m.get("t") == "playlists"
                        and len(m["items"][0].get("trackIds", [])) == 1, 2, t0)
    checker.check("playlist.add appends a track id",
                  lists is not None and lists["items"][0]["trackIds"] == [items[1]["id"]], lists)
    t0 = time.time()
    client.send("playlist.add", value=items[2]["id"])
    client.wait(lambda m: m.get("t") == "playlists"
                and len(m["items"][0].get("trackIds", [])) == 2, 2, t0)
    t0 = time.time()
    client.send("playlist.play", value=1)
    playing = client.wait_state(state="playing", queueIndex=1, timeout=3, since=t0)
    queue = client.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 2, 2, t0)
    checker.check("playlist.play replaces the queue and starts the chosen row",
                  playing is not None and queue is not None
                  and queue["items"][0]["id"] == items[1]["id"]
                  and queue["items"][1]["id"] == items[2]["id"],
                  playing and playing.get("track", {}).get("title"))
    time.sleep(0.3)
    client.send("transport.stop")

    # State changes that must survive a restart.
    client.send("volume.set", value=0.33)
    client.send("queue.cycleRepeat")
    client.send("transport.toggleReplayGain")
    client.send("equalizer.toggle")
    client.send("equalizer.setBand", band=2, value=4.5)
    client.wait_state(volume=0.33, repeat="all", replayGain=False, eqEnabled=True, timeout=3)
    time.sleep(0.9)  # the core flushes its settings file periodically
    checker.check("core.json is written to the isolated settings directory",
                  (settings / "core.json").is_file(), settings)
    client.close()
    core.stop()

    # Restart with the same settings directory and verify restoration.
    t0 = time.time()
    core = CoreProcess(FIXTURES / "formats", pipe, settings_dir=settings)
    if not checker.check("core restarts with saved settings", core.wait_log("tracks from", 8),
                         core.lines):
        core.stop()
        return checker.finish()
    client = connect(pipe)
    if not checker.check("pipe client reattaches", client is not None):
        core.stop()
        return checker.finish()
    state = client.wait(lambda m: m.get("t") == "state" and m.get("volume") == 0.33, 4, t0)
    checker.check("volume, repeat, ReplayGain and EQ are restored",
                  state is not None and state.get("repeat") == "all"
                  and state.get("replayGain") is False and state.get("eqEnabled") is True
                  and abs(state["eqBands"][2] - 4.5) < 0.01,
                  state and {k: state.get(k) for k in
                             ("volume", "repeat", "replayGain", "eqEnabled", "eqBands")})
    lists = client.wait(lambda m: m.get("t") == "playlists"
                        and len(m.get("items", [])) == 1, 4, t0)
    checker.check("playlist is restored",
                  lists is not None and lists["items"][0]["name"] == "Road Trip"
                  and len(lists["items"][0]["trackIds"]) == 2 and lists["active"] == 0, lists)
    queue = client.wait(lambda m: m.get("t") == "queue" and len(m.get("items", [])) == 2, 4, t0)
    checker.check("queue and current row are restored",
                  queue is not None and queue.get("index") == 1,
                  queue and (queue.get("index"), [i["id"] for i in queue["items"]]))
    state = client.wait_state(volume=0.33, timeout=2, since=t0)
    checker.check("restored core is stopped and never auto-plays",
                  state is not None and state.get("state") == "stopped",
                  state and state.get("state"))
    client.close()
    core.stop()
    shutil.rmtree(settings, ignore_errors=True)
    return checker.finish()


if __name__ == "__main__":
    raise SystemExit(main())
