#!/usr/bin/env python3
"""Claude Code hook for CLOUD sessions (claude.ai/code, other computers): reports the session to the cube.

The cube is on the home network, so a cloud session cannot reach it. This hook posts a small summary of each
event to a secret ntfy.sh channel; cubitch_cloud_relay.py on the home PC (started by the voice bridge) reads the
channel and passes the events on to the cube.

It does nothing unless CUBITCH_NTFY is set (the channel address, e.g. https://ntfy.sh/cubitch-1a2b...), so the
same hook in a repository's .claude/settings.json is a no-op in local sessions, which report through
cubitch-hook.ps1 / .sh directly. Set CUBITCH_NTFY as an environment variable of the cloud environment.

Sent per event, nothing else: event name, a short session id, project name, tool name, notification type and up
to 90 characters of the notification text or of the last answer. No code, no commands, no file contents.
Standard library only; never fails, never waits more than 3 s.
"""
import json
import os
import subprocess
import sys
import urllib.request


def tls():
    """TLS context with certifi's CA list when it is installed. On some Windows PCs Python's own view of the
    system store has an expired root for Let's Encrypt (ntfy.sh fails to verify while browsers are fine)."""
    import ssl
    try:
        import certifi
        return ssl.create_default_context(cafile=certifi.where())
    except Exception:
        return ssl.create_default_context()


def project_name(cwd):
    if os.environ.get("CUBITCH_PROJECT"):
        return os.environ["CUBITCH_PROJECT"]
    try:
        url = subprocess.run(["git", "-C", cwd, "remote", "get-url", "origin"], capture_output=True, text=True, timeout=3).stdout.strip()
        if url:
            name = url.rstrip("/")
            name = name[:-4] if name.endswith(".git") else name
            return name.replace("\\", "/").replace(":", "/").rsplit("/", 1)[-1]
    except Exception:
        pass
    return os.path.basename(cwd.rstrip("/\\")) or "?"


def main():
    channel = os.environ.get("CUBITCH_NTFY", "").strip()
    if not channel:
        return
    ev = json.loads(sys.stdin.buffer.read().decode("utf-8", "replace") or "{}")
    name = ev.get("hook_event_name", "")
    if not name:
        return
    note = ev.get("message") or ev.get("last_assistant_message") or ""
    out = {
        "e": name,
        "s": str(ev.get("session_id", ""))[:11],
        "p": project_name(ev.get("cwd") or os.getcwd())[:30],
        "t": str(ev.get("tool_name", ""))[:22],
        "n": str(ev.get("notification_type", ""))[:30],
        "m": " ".join(str(note).split())[:90],
    }
    req = urllib.request.Request(channel, data=json.dumps(out, ensure_ascii=False).encode("utf-8"), method="POST",
                                 headers={"Content-Type": "application/json", "X-Cubitch": "1"})
    urllib.request.urlopen(req, timeout=3, context=tls()).close()


if __name__ == "__main__":
    try:
        main()
    except Exception:
        pass
    sys.exit(0)
