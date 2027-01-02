# SPDX-License-Identifier: Apache-2.0
"""ctest cli.camera.<case>: the program depz-camera where a person meets it (Linux).

  full_disk       an engine pack and a model that do not fit: exit 9, and the text says the disk is full
  not_writable    a cache folder that is not the user's: the command `check` names repairs it, a space in
                  the path included, whether the folder is there or not
  cancel_prepare  Ctrl+C in a terminal: exit 130, and "Cancelled." stands on a line of its own
  interrupt_check Ctrl+C ends `check` at once

camera_command_trials.py CASE DEPZ_CAMERA UNIT_HTTP_LOCAL ENGINES_JSON. Exit 77: skipped, with the reason."""
import errno
import functools
import http.server
import json
import os
import platform
import pty
import re
import select
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

CASE, CAMERA, UNIT, ENGINES = sys.argv[1:5]
SKIPPED = 77


def skip(reason: str):
    print(f"skipped: {reason}")
    sys.exit(SKIPPED)


def in_own_mounts():
    """This program again, in a mount namespace of its own: as root, else as root of a user namespace."""
    if os.environ.get("DEPZ_TRIAL_MOUNTS"):
        return
    for how in (["unshare", "-m"], ["unshare", "-r", "-m"]):
        try:
            tried = subprocess.run([*how, "mount", "-t", "tmpfs", "none", "/mnt"], capture_output=True)
        except FileNotFoundError:
            skip("no unshare on this computer")
        if tried.returncode == 0:
            os.environ["DEPZ_TRIAL_MOUNTS"] = "1"
            sys.exit(subprocess.run([*how, sys.executable, "-I", *sys.argv]).returncode)
    skip("this user may not mount a small file system")


def mount(where: Path, options: str):
    where.mkdir(parents=True, exist_ok=True)
    subprocess.run(["mount", "-t", "tmpfs", "-o", options, "none", str(where)], check=True)


def environment(home: Path, **more) -> dict:
    env = {k: v for k, v in os.environ.items() if not k.startswith(("DEPZ_", "XDG_"))}
    return {**env, "HOME": str(home), "DEPZ_TEST_NO_DEVICES": "1", "DEPZ_TEST_LOOPBACK_ONLY": "1", "TERM": "xterm", **more}


def pack_file() -> "tuple[str, int]":
    """The file of the pack "cpu" for this computer: its name and size."""
    row = json.loads(Path(ENGINES).read_text(encoding="utf-8"))["components"]["ort-cpu"]["platforms"].get(
        f"linux-{platform.machine()}")
    if row is None:
        skip(f"no engine pack for {platform.machine()}")
    return row["url"].rsplit("/", 1)[1], row["size"]


def expect(what: bool, said):
    if not what:
        sys.exit(f"FAILED {CASE}: {said}")


def full_disk(tmp: Path):
    in_own_mounts()
    name, size = pack_file()
    (tmp / "index").mkdir()
    with open(tmp / "index" / name, "wb") as f:
        f.truncate(size)
    mount(tmp / "small", "size=5m")
    r = subprocess.run([CAMERA, "prepare", "--engine", "onnx-cpu"], capture_output=True, text=True,
                       env=environment(tmp / "small", DEPZ_ENGINE_INDEX=str(tmp / "index")))
    expect(r.returncode == 9, (r.returncode, r.stderr))
    expect("The disk is full" in r.stderr and "Without a name" not in r.stderr, r.stderr)
    mount(tmp / "disk", "size=20m")
    r = subprocess.run([UNIT, "-tc=*a disk too small for the model*"], capture_output=True, text=True,
                       env={**os.environ, "DEPZ_TEST_SMALL_DISK": str(tmp / "disk")})
    expect(r.returncode == 0 and "skipped:" not in r.stdout and " 1 passed" in r.stdout, r.stdout + r.stderr)


def not_writable(tmp: Path):
    in_own_mounts()
    home = tmp / "it's a home"
    mount(home, "size=5m")
    (home / "there" / "depz").mkdir(parents=True)
    for cache, command in (("there", "chown"), ("not there", "install")):
        subprocess.run(["mount", "-o", "remount,bind,ro", str(home)], check=True)
        r = subprocess.run([CAMERA, "check", "--json"], capture_output=True, text=True,
                           env=environment(home, XDG_CACHE_HOME=str(home / cache)))
        subprocess.run(["mount", "-o", "remount,bind,rw", str(home)], check=True)
        found = [c for c in json.loads(r.stdout)["checks"] if c["id"] == "model_cache"]
        expect(r.returncode == 5 and found and found[0].get("code") == "not_writable", r.stdout)
        expect(str(home) not in r.stdout, r.stdout)
        fix = found[0]["fix"]
        expect(fix.startswith(f"sudo {command} ") and "~/" in fix, fix)
        # typed in a shell, it does what it says
        subprocess.run(["sh", "-c", fix.removeprefix("sudo ")], check=True, env=environment(home, USER=str(os.getuid())))
        expect((home / cache / "depz").is_dir() and sorted(p.name for p in home.iterdir()) in (
            ["there"], ["not there", "there"]), (fix, sorted(home.iterdir())))


class Slow(http.server.BaseHTTPRequestHandler):
    def __init__(self, size, *a):
        self.size = size
        super().__init__(*a)

    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(self.size))
        self.end_headers()
        try:
            for _ in range(600):
                self.wfile.write(bytes(20000))
                time.sleep(0.05)
        except OSError:
            pass  # cancelled

    def log_message(self, *a):
        pass


def cancel_prepare(tmp: Path):
    _, size = pack_file()
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Slow, size))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    screen, terminal = pty.openpty()
    p = subprocess.Popen([CAMERA, "prepare", "--engine", "onnx-cpu"], stderr=terminal, stdout=terminal,
                         env=environment(tmp, DEPZ_ENGINE_INDEX=f"http://127.0.0.1:{server.server_port}/"))
    os.close(terminal)
    text, sent, end = "", False, time.monotonic() + 60
    while time.monotonic() < end:
        if select.select([screen], [], [], 0.2)[0]:
            try:
                piece = os.read(screen, 4096).decode(errors="replace")
            except OSError:  # the program is gone
                break
            if not piece:
                break
            text += piece
        if not sent and "depz: engine files" in text:
            p.send_signal(signal.SIGINT)
            sent = True
    if not sent and "libcurl" in text:
        skip("no libcurl on this computer")
    expect(sent and p.wait(10) == 130, (p.poll(), text))
    expect(re.search(r"(^|\n)Cancelled\. ", text) is not None, repr(text[-300:]))


def interrupt_check(tmp: Path):
    # A pipe for the record of an installed runtime: reading it, the program waits in the middle of the check
    # for as long as this test holds the other end, however fast or busy the computer is.
    runtime = tmp / ".local" / "share" / "depz" / "engines" / "_runtimes" / "ort-cpu-0-trial"
    runtime.mkdir(parents=True)
    record = runtime / ".depz-component.json"
    os.mkfifo(record)
    p = subprocess.Popen([CAMERA, "check", "--no-camera-scan"], env=environment(tmp), stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE)
    held = None
    while held is None:
        try:
            held = os.open(record, os.O_WRONLY | os.O_NONBLOCK)
        except OSError as e:  # nobody reads it yet
            expect(e.errno == errno.ENXIO and p.poll() is None, (e, p.returncode, "the check has not read the record"))
            time.sleep(0.01)
    p.send_signal(signal.SIGINT)
    try:
        p.wait(timeout=30)
    except subprocess.TimeoutExpired:
        pass  # it did not end: let it go on, and show what it says
    record.unlink()  # it is read more than once
    os.close(held)
    out, err = p.communicate(timeout=60)
    expect(p.returncode == 130 and out == b"", (p.returncode, out, err))


with tempfile.TemporaryDirectory(prefix="depz-trial-") as folder:
    try:
        {"full_disk": full_disk, "not_writable": not_writable, "cancel_prepare": cancel_prepare,
         "interrupt_check": interrupt_check}[CASE](Path(folder))
        print(f"{CASE}: as it should")
    finally:
        for m in reversed([line.split()[1] for line in Path("/proc/self/mounts").read_text().splitlines()]):
            if m.startswith(folder):
                subprocess.run(["umount", m.encode().decode("unicode_escape")], check=False)
