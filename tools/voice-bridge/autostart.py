#!/usr/bin/env python3
"""Start the Cubitch voice bridge at Windows logon, hidden, and restart it when it stops.

    python tools/voice-bridge/autostart.py --install   # autostart at logon + start it now
    python tools/voice-bridge/autostart.py --status    # is it running, where is the log
    python tools/voice-bridge/autostart.py --restart   # after a git pull or a voice-bridge.conf change
    python tools/voice-bridge/autostart.py --stop      # stop it (until the next logon or --start)
    python tools/voice-bridge/autostart.py --start
    python tools/voice-bridge/autostart.py --remove    # no autostart, and stop it

--install puts one small file in your Startup folder (shell:startup), "Cubitch voice bridge.vbs": no admin rights,
no Task Scheduler, delete the file and it is gone. At logon it runs this script with --run under pythonw (no
window), which starts cubitch_voice.py and starts it again 10 s after it stops (up to a minute when it keeps
failing). The bridge's output goes to bridge-console.log next to this script (the decisions stay in
voice-bridge.log). Only one copy runs: a second --run exits at once.
"""

import argparse
import ctypes
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BRIDGE = os.path.join(HERE, "cubitch_voice.py")
CONSOLE_LOG = os.path.join(HERE, "bridge-console.log")
PID_FILE = os.path.join(HERE, "bridge-autostart.pid")
LINK_NAME = "Cubitch voice bridge.vbs"
MUTEX = "Local\\CubitchVoiceBridge"
NO_WINDOW = 0x08000000
DETACHED = 0x00000008
MAX_LOG = 2 * 1024 * 1024


def startup_dir():
    return os.path.join(os.environ.get("APPDATA", ""), "Microsoft", "Windows", "Start Menu", "Programs", "Startup")


def pythonw():
    """pythonw.exe next to the running python.exe: no console window."""
    exe = sys.executable
    w = os.path.join(os.path.dirname(exe), "pythonw.exe")
    return w if os.path.exists(w) else exe


def link_path():
    return os.path.join(startup_dir(), LINK_NAME)


def log(msg):
    with open(CONSOLE_LOG, "a", encoding="utf-8") as f:
        f.write(time.strftime("%Y-%m-%d %H:%M:%S ") + msg + "\n")


def rotate():
    try:
        if os.path.getsize(CONSOLE_LOG) > MAX_LOG:
            os.replace(CONSOLE_LOG, CONSOLE_LOG + ".1")
    except OSError:
        pass


def read_pid():
    try:
        with open(PID_FILE, encoding="ascii") as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return 0


def alive(pid):
    if not pid:
        return False
    k = ctypes.windll.kernel32
    h = k.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return False
    code = ctypes.c_ulong()
    ok = k.GetExitCodeProcess(h, ctypes.byref(code))
    k.CloseHandle(h)
    return bool(ok) and code.value == 259  # STILL_ACTIVE


def run_forever():
    """The supervisor (pythonw, no window): keeps cubitch_voice.py running."""
    k = ctypes.windll.kernel32
    handle = k.CreateMutexW(None, False, MUTEX)
    if not handle or k.GetLastError() == 183:  # ERROR_ALREADY_EXISTS: one is running
        return
    with open(PID_FILE, "w", encoding="ascii") as f:
        f.write(str(os.getpid()))
    delay = 10
    while True:
        rotate()
        log("starting the bridge")
        started = time.time()
        with open(CONSOLE_LOG, "a", encoding="utf-8") as out:
            p = subprocess.Popen([sys.executable, "-u", BRIDGE], cwd=HERE, stdin=subprocess.DEVNULL, stdout=out,
                                 stderr=subprocess.STDOUT, creationflags=NO_WINDOW,
                                 env=dict(os.environ, PYTHONIOENCODING="utf-8"))
            code = p.wait()
        ran = time.time() - started
        delay = 10 if ran > 120 else min(delay * 2, 60)  # it ran a while: restart soon; it keeps dying: slow down
        log(f"the bridge stopped (exit {code} after {ran:.0f} s), starting again in {delay} s")
        time.sleep(delay)


def start():
    pid = read_pid()
    if alive(pid):
        print(f"already running (pid {pid})")
        return
    subprocess.Popen([pythonw(), os.path.abspath(__file__), "--run"], cwd=HERE, creationflags=DETACHED | NO_WINDOW,
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
    for _ in range(20):
        time.sleep(0.25)
        if alive(read_pid()) and read_pid() != pid:
            break
    print(f"started (pid {read_pid()}); the bridge's output goes to {CONSOLE_LOG}")


def stop():
    pid = read_pid()
    if not alive(pid):
        print("not running")
        return
    # /T: the supervisor and the bridge it started (and its claude / ffmpeg, if any)
    subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(f"stopped (pid {pid})")


def install():
    if not os.path.isdir(startup_dir()):
        sys.exit("no Startup folder: " + startup_dir())
    cmd = f'"{pythonw()}" "{os.path.abspath(__file__)}" --run'
    vbs = ("' Cubitch voice bridge: starts at logon, hidden. Remove: python tools\\voice-bridge\\autostart.py --remove\r\n"
           'CreateObject("WScript.Shell").Run "' + cmd.replace('"', '""') + '", 0, False\r\n')
    with open(link_path(), "w", encoding="utf-16") as f:  # Windows Script Host reads UTF-16 with BOM: any path
        f.write(vbs)
    print("autostart at logon:", link_path())
    start()


def remove():
    try:
        os.remove(link_path())
        print("autostart removed:", link_path())
    except FileNotFoundError:
        print("no autostart was set up")
    stop()


def status():
    pid = read_pid()
    print("autostart at logon:", ("yes, " + link_path()) if os.path.exists(link_path()) else "no")
    print("running:", f"yes (pid {pid})" if alive(pid) else "no")
    print("output:", CONSOLE_LOG)
    try:
        with open(CONSOLE_LOG, encoding="utf-8", errors="replace") as f:
            tail = f.readlines()[-8:]
        print("".join("  " + line for line in tail), end="")
    except OSError:
        pass


def main():
    if os.name != "nt":
        sys.exit("autostart.py is for Windows; elsewhere run cubitch_voice.py from a service manager (systemd, launchd)")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    for name in ("install", "remove", "start", "stop", "restart", "status", "run"):
        g.add_argument("--" + name, action="store_true", help=argparse.SUPPRESS if name == "run" else None)
    a = ap.parse_args()
    if a.run:
        run_forever()
    elif a.install:
        install()
    elif a.remove:
        remove()
    elif a.start:
        start()
    elif a.stop:
        stop()
    elif a.restart:
        stop()
        time.sleep(1)
        start()
    else:
        status()


if __name__ == "__main__":
    main()
