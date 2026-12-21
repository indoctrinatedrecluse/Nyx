#!/usr/bin/env python3
"""Verify that nyx-core keeps playing and preserves queue/position when a
client disconnects and reconnects (simulating a nyx-host crash/restart).
"""

import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nyx_harness as h  # noqa: E402


def main() -> int:
    chk = h.Checker("Core survival across host restart")
    pipe = h.unique_pipe("restart")
    core = h.CoreProcess(h.FIXTURES / "music", pipe)
    try:
        chk.check("core starts and listens on pipe", core.wait_log("serving") or core.alive())

        c1 = h.connect(pipe, timeout=6.0)
        chk.check("first client connects", c1 is not None)
        if not c1:
            return chk.finish()

        hello1 = c1.wait(lambda m: m.get("t") == "hello", timeout=4.0)
        chk.check("first client receives hello", hello1 is not None)

        c1.send("transport.play")
        st1 = c1.wait_state(timeout=5.0, state="playing")
        chk.check("playback enters playing state", st1 is not None)
        time.sleep(0.45)
        st1b = c1.latest("state") or {}
        pos_before = st1b.get("positionMs", 0)
        queue_before = st1b.get("queueCount", 0)
        c1.close()

        # Simulate host downtime while core continues decoding/playing
        time.sleep(0.65)
        chk.check("core remains alive after client disconnect", core.alive())

        c2 = h.connect(pipe, timeout=6.0)
        chk.check("reconnected client connects", c2 is not None)
        if not c2:
            return chk.finish()

        hello2 = c2.wait(lambda m: m.get("t") == "hello", timeout=4.0)
        chk.check("reconnected client receives hello", hello2 is not None)

        st2 = c2.wait(lambda m: m.get("t") == "state", timeout=4.0)
        chk.check("reconnected client receives state snapshot", st2 is not None)
        if st2:
            chk.check("core still playing after reconnect",
                      st2.get("state") == "playing", f"state={st2.get('state')}")
            chk.check("queue count preserved across reconnect",
                      st2.get("queueCount", 0) == queue_before,
                      f"{queue_before} -> {st2.get('queueCount', 0)}")
            chk.check("playback position advanced while disconnected",
                      st2.get("positionMs", 0) > pos_before,
                      f"{pos_before} -> {st2.get('positionMs', 0)}")
        c2.close()
    finally:
        core.stop()
        shutil.rmtree(core.settings_dir, ignore_errors=True)

    return chk.finish()


if __name__ == "__main__":
    raise SystemExit(main())
