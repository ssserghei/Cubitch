#!/usr/bin/env python3
"""Relay on the home PC: Claude Code CLOUD sessions -> the cube.

Cloud sessions post their events to a secret ntfy.sh channel (cubitch_cloud_hook.py). This relay listens to the
channel and posts every event to the cube's /api/claude, like a local hook does, with the session shown as
"<project> (cloud)".

Settings: ntfy=<channel address> in tools/claude-hooks/cubitch-hook.conf (next to url= and token=), or the
environment variable CUBITCH_NTFY. Without a channel the relay does nothing.

The voice bridge starts it in the background (start_background()); it also runs on its own:
  python tools/claude-hooks/cubitch_cloud_relay.py
"""
import json
import os
import sys
import threading
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def tls():
    """TLS context with certifi's CA list when it is installed. On some Windows PCs Python's own view of the
    system store has an expired root for Let's Encrypt (ntfy.sh fails to verify while browsers are fine)."""
    import ssl
    try:
        import certifi
        return ssl.create_default_context(cafile=certifi.where())
    except Exception:
        return ssl.create_default_context()


def load_conf():
    conf = {"url": "", "token": "", "ntfy": ""}
    path = os.path.join(HERE, "cubitch-hook.conf")
    if os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f:
            for line in f:
                if "=" in line and not line.strip().startswith("#"):
                    k, v = line.split("=", 1)
                    if k.strip().lower() in conf:
                        conf[k.strip().lower()] = v.strip()
    for k in conf:
        conf[k] = os.environ.get("CUBITCH_" + k.upper(), conf[k])
    return conf


def to_cube(conf, msg, log=print):
    """One channel message -> one hook event on the cube."""
    try:
        m = json.loads(msg)
    except ValueError:
        return
    if not isinstance(m, dict) or not m.get("e"):
        return
    event = {
        "hook_event_name": m["e"],
        "session_id": "w" + str(m.get("s", ""))[:11],
        "tool_name": m.get("t", ""),
        "notification_type": m.get("n", ""),
        "message": m.get("m", ""),
        "last_assistant_message": m.get("m", ""),
    }
    project = str(m.get("p") or "?")[:28] + " (cloud)"
    url = conf["url"].rstrip("/") + "/api/claude?project=" + urllib.parse.quote(project)
    req = urllib.request.Request(url, data=json.dumps(event).encode("utf-8"), method="POST",
                                 headers={"Content-Type": "application/json", "X-Cubitch-Token": conf["token"]})
    try:
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        opener.open(req, timeout=4).close()
        log(f"cloud: {m.get('p')} {m['e']} {m.get('t', '')}")
    except Exception as e:
        log(f"cloud: cube not reachable ({e})")


def run(conf=None, stop=None, log=print):
    conf = conf or load_conf()
    if not conf["ntfy"] or not conf["url"]:
        log("cloud relay: no ntfy channel or cube address configured, not started")
        return
    since = "1m"  # what arrived while the bridge was starting; older events would only replay stale sounds
    while not (stop and stop.is_set()):
        try:
            with urllib.request.urlopen(conf["ntfy"].rstrip("/") + "/json?since=" + since, timeout=90, context=tls()) as r:
                for raw in r:
                    line = json.loads(raw.decode("utf-8") or "{}")
                    if line.get("event") == "message":
                        since = line.get("id", since)
                        to_cube(conf, line.get("message", ""), log)
                    if stop and stop.is_set():
                        return
        except Exception as e:
            if "timed out" not in str(e):
                log(f"cloud relay: {e}; reconnecting")
            time.sleep(5)


def start_background(log=print):
    """Started by the voice bridge. Returns the thread, or None when no channel is configured."""
    conf = load_conf()
    if not conf["ntfy"]:
        return None
    t = threading.Thread(target=run, args=(conf, None, log), daemon=True, name="cloud-relay")
    t.start()
    log("cloud relay: listening to the ntfy channel")
    return t


if __name__ == "__main__":
    try:
        run(log=lambda s: print(s, flush=True))
    except KeyboardInterrupt:
        sys.exit(0)
