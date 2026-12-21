"""Shared helpers for the Nyx end-to-end tests.

The core and the host are separate processes that talk NDJSON over a Windows
named pipe, so the tests drive them the same way a client does: spawn
nyx-core with an isolated settings directory and a private pipe name, connect
through the pipe, send commands and wait for the messages the contract
promises (see src/api/nyx_api.h).

Paths and executables can be overridden with environment variables:
  NYX_CORE   path to nyx-core.exe            (default: build/debug/src/core/nyx-core.exe)
  NYX_HOST   path to nyx-host.exe            (default: build/debug/nyx-host.exe)
  NYX_ROOT   repository root                 (default: parent of tests/)
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(os.environ.get("NYX_ROOT") or Path(__file__).resolve().parent.parent)
FIXTURES = ROOT / "tests" / "fixtures"
CORE = Path(os.environ.get("NYX_CORE") or ROOT / "build" / "debug" / "src" / "core" / "nyx-core.exe")
HOST = Path(os.environ.get("NYX_HOST") or ROOT / "build" / "debug" / "nyx-host.exe")

CONTRACT = "0.4"
CORE_VERSION = "0.4.0"


def unique_pipe(tag):
    """A private pipe name so concurrent test runs never share a core."""
    return r"\\.\pipe\nyx-test-%s-%d" % (tag, os.getpid())


class Checker:
    """Collects PASS/FAIL lines and turns them into the process exit code."""

    def __init__(self, title):
        self.title = title
        self.results = []

    def check(self, name, ok, detail=""):
        ok = bool(ok)
        self.results.append((name, ok))
        line = ("PASS " if ok else "FAIL ") + name
        if detail:
            line += " :: " + str(detail)[:260]
        print(line)
        sys.stdout.flush()
        return ok

    def finish(self):
        failed = [name for name, ok in self.results if not ok]
        print("\n%s: %d/%d checks passed" % (self.title, len(self.results) - len(failed),
                                             len(self.results)))
        if failed:
            print("FAILED:")
            for name in failed:
                print("  -", name)
        return 1 if failed else 0


class CoreProcess:
    """A nyx-core child process with an isolated settings directory."""

    def __init__(self, music, pipe, settings_dir=None):
        self.pipe = pipe
        self.settings_dir = Path(settings_dir) if settings_dir else Path(
            tempfile.mkdtemp(prefix="nyx-settings-"))
        env = dict(os.environ, NYX_SETTINGS_DIR=str(self.settings_dir))
        env.setdefault("NYX_AUDIO_NULL", "1")
        self.proc = subprocess.Popen(
            [str(CORE), "--music", str(music), "--pipe", pipe],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
            encoding="utf-8", errors="replace", env=env)
        self.lines = []
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        for line in self.proc.stdout:
            self.lines.append(line.rstrip("\n"))

    def wait_log(self, needle, timeout=8.0):
        end = time.time() + timeout
        while time.time() < end:
            if any(needle in line for line in self.lines):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.05)
        return False

    def alive(self):
        return self.proc.poll() is None

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()


class PipeClient:
    """Line-oriented NDJSON client for the core's named pipe."""

    def __init__(self, pipe):
        self.f = open(pipe, "r+b", buffering=0)
        self.messages = []
        self.buf = bytearray()
        self.alive = True
        self.lock = threading.Lock()
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        try:
            while self.alive:
                chunk = self.f.read(4096)
                if not chunk:
                    break
                self.buf.extend(chunk)
                while b"\n" in self.buf:
                    line, _, rest = self.buf.partition(b"\n")
                    self.buf = bytearray(rest)
                    if not line.strip():
                        continue
                    try:
                        msg = json.loads(line.decode("utf-8", "replace"))
                    except ValueError:
                        continue
                    with self.lock:
                        self.messages.append((time.time(), msg))
        except OSError:
            pass

    def send(self, name, **kw):
        obj = {"t": "cmd", "name": name}
        obj.update(kw)
        self.send_raw(json.dumps(obj))

    def send_raw(self, line):
        try:
            self.f.write((line + "\n").encode("utf-8"))
        except OSError:
            pass

    def snapshot(self):
        with self.lock:
            return list(self.messages)

    def wait(self, pred, timeout=3.0, since=0.0):
        end = time.time() + timeout
        while time.time() < end:
            for ts, msg in self.snapshot():
                if ts >= since and pred(msg):
                    return msg
            time.sleep(0.015)
        return None

    def wait_state(self, timeout=3.0, since=0.0, **expect):
        def pred(msg):
            return msg.get("t") == "state" and all(msg.get(k) == v for k, v in expect.items())
        return self.wait(pred, timeout, since)

    def latest(self, kind):
        for _, msg in reversed(self.snapshot()):
            if msg.get("t") == kind:
                return msg
        return None

    def close(self):
        self.alive = False
        try:
            self.f.close()
        except OSError:
            pass


def connect(pipe, timeout=5.0):
    end = time.time() + timeout
    while time.time() < end:
        try:
            return PipeClient(pipe)
        except OSError:
            time.sleep(0.1)
    return None


def host_env():
    """Environment for nyx-host: Qt's bin directory on PATH when available."""
    env = dict(os.environ)
    candidates = [env.get("QT_ROOT_DIR"), env.get("QTDIR"), r"C:\Qt\6.12.1\msvc2022_64"]
    for base in candidates:
        if base and os.path.isdir(os.path.join(base, "bin")):
            env["PATH"] = os.path.join(base, "bin") + os.pathsep + env.get("PATH", "")
            break
    return env


def run_host(*args, timeout=60, cwd=None):
    """Run nyx-host in CLI mode and return (returncode, stdout, stderr)."""
    proc = subprocess.run([str(HOST)] + [str(a) for a in args], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", env=host_env(),
                          cwd=str(cwd) if cwd else str(ROOT), timeout=timeout)
    return proc.returncode, proc.stdout, proc.stderr


def require_host(checker):
    """Fail fast with a clear message when nyx-host has not been built."""
    if HOST.is_file():
        return True
    checker.check("nyx-host.exe exists at %s" % HOST, False,
                  "build the project with Qt 6.12 or set NYX_HOST")
    return False


def copy_fixtures(name, destination):
    """Copy tests/fixtures/<name> into destination (created fresh)."""
    destination = Path(destination)
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(FIXTURES / name, destination)
    return destination
