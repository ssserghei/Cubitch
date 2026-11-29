#!/usr/bin/env python3
"""Claude Code PermissionRequest hook: lets the Cubitch cube answer a permission prompt by voice.

Claude Code runs this (synchronously, not async) when a tool call needs your approval. It hands the request to the
voice bridge (cubitch_voice.py) on this PC and waits for its answer:

  * the bridge said allow / deny (you held the cube's button and said "да" / "нет")  -> that decision, once;
  * anything else (bridge not running, cube off, a risky command, you are at the keyboard, no answer in time)
    -> prints nothing and exits 0, so Claude Code shows its usual dialog.

It never grants a permanent rule ("always allow"), never changes the tool's input and never fails loudly.
Installed by:  python tools/claude-hooks/install.py --voice
"""
import json
import os
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def setting(name, default):
    env = os.environ.get("CUBITCH_VOICE_" + name.upper())
    if env:
        return env
    path = os.path.join(HERE, "voice-bridge.conf")
    if os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f:
            for line in f:
                k, _, v = line.partition("=")
                if k.strip().lower() == name and v.strip():
                    return v.strip()
    return default


def main():
    if os.environ.get("CUBITCH_TALK"):  # the bridge's own Claude Code runs: no voice prompts inside a voice answer
        return
    try:
        hook = json.loads(sys.stdin.buffer.read().decode("utf-8") or "{}")
    except ValueError:
        return
    if hook.get("hook_event_name") not in (None, "PermissionRequest"):
        return
    port = setting("port", "8765")
    wait = float(setting("ask_wait", "45"))
    req = urllib.request.Request(f"http://127.0.0.1:{port}/permission", data=json.dumps(hook).encode("utf-8"), method="POST",
                                 headers={"Content-Type": "application/json"})
    try:
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        with opener.open(req, timeout=wait + 15) as r:
            answer = json.loads(r.read().decode("utf-8") or "{}")
    except Exception:
        return  # no bridge: the normal dialog
    decision = answer.get("decision")
    if decision == "allow":
        out = {"behavior": "allow"}
    elif decision == "deny":
        heard = answer.get("heard", "")
        out = {"behavior": "deny", "message": f"The user denied this by voice on the Cubitch cube (heard: \"{heard}\")."}
    else:
        return
    sys.stdout.write(json.dumps({"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": out}}))


if __name__ == "__main__":
    try:
        main()
    except Exception:
        pass
    sys.exit(0)
