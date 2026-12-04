#!/usr/bin/env python3
"""Adds (or removes) the Cubitch hooks in a Claude Code settings file without touching anything else in it.

  python tools/claude-hooks/install.py                 # ~/.claude/settings.json: every project on this PC
  python tools/claude-hooks/install.py --project DIR   # DIR/.claude/settings.local.json: one project
  python tools/claude-hooks/install.py --remove        # take the Cubitch hooks out again
  python tools/claude-hooks/install.py --voice         # also answer permission prompts by voice on the cube
                                                       # (tools/voice-bridge; --no-voice takes only that hook out)

A backup (settings.json.bak-<time>) is written next to the file before it is changed. Other hooks and settings
are kept; running it twice does not add the hooks twice. Start a new Claude Code session afterwards.
"""
import argparse
import json
import os
import shutil
import sys
import time

EVENTS = ["SessionStart", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PostToolUseFailure",
          "PermissionRequest", "PermissionDenied", "Notification", "Stop", "StopFailure", "SessionEnd"]
HERE = os.path.dirname(os.path.abspath(__file__))


def our_hook(event=""):
    # Async everywhere, so Claude Code never waits for the cube - except SessionEnd: an async hook started while
    # Claude Code exits is usually cut off, and the session would then hang on the cube until it times out.
    # The script itself gives up after 2 s.
    background = event != "SessionEnd"
    if os.name == "nt":
        script = os.path.join(HERE, "cubitch-hook.ps1").replace("\\", "/")
        return {"type": "command", "command": "powershell.exe",
                "args": ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script], "async": background, "timeout": 5}
    return {"type": "command", "command": os.path.join(HERE, "cubitch-hook.sh"), "async": background, "timeout": 5}


def voice_hook():
    # Synchronous on purpose: Claude Code waits for the answer. The script itself gives up after ask_wait + 15 s.
    script = os.path.join(HERE, "..", "voice-bridge", "cubitch_permission.py")
    script = os.path.normpath(script).replace("\\", "/")
    return {"type": "command", "command": sys.executable.replace("\\", "/"), "args": [script], "timeout": 90}


def is_ours(hook):
    text = json.dumps(hook)
    return "cubitch-hook" in text or "/api/claude" in text


def is_voice(hook):
    return "cubitch_permission" in json.dumps(hook)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--project", help="install into DIR/.claude/settings.local.json instead of the global file")
    ap.add_argument("--remove", action="store_true", help="remove the Cubitch hooks")
    ap.add_argument("--voice", action="store_true", help="add the PermissionRequest hook of the voice bridge")
    ap.add_argument("--no-voice", action="store_true", help="remove only the voice bridge hook")
    a = ap.parse_args()
    path = (os.path.join(a.project, ".claude", "settings.local.json") if a.project
            else os.path.join(os.path.expanduser("~"), ".claude", "settings.json"))
    data = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f:
            data = json.load(f)
        backup = path + ".bak-" + time.strftime("%Y%m%d-%H%M%S")
        shutil.copy2(path, backup)
        print("backup:", backup)
    hooks = data.setdefault("hooks", {})
    if a.no_voice:
        a.voice = False
        events = ["PermissionRequest"]
    else:
        events = EVENTS
    had_voice = any(is_voice(h) for g in hooks.get("PermissionRequest", []) for h in g.get("hooks", []))
    for event in events:
        groups = hooks.get(event, [])
        for group in groups:  # drop our entries wherever they are, keep everything else
            group["hooks"] = [h for h in group.get("hooks", [])
                              if not (is_voice(h) if a.no_voice else (is_ours(h) or is_voice(h)))]
        groups = [g for g in groups if g.get("hooks")]
        if not a.remove and not a.no_voice:
            groups.append({"hooks": [our_hook(event)]})
            if event == "PermissionRequest" and (a.voice or had_voice):
                groups.append({"hooks": [voice_hook()]})
        if groups:
            hooks[event] = groups
        else:
            hooks.pop(event, None)
    if not hooks:
        data.pop("hooks", None)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(("removed from" if a.remove else "voice hook removed from" if a.no_voice else "installed in"), path)
    if a.voice and not a.remove:
        print("voice answers: on. Start the bridge: python tools/voice-bridge/cubitch_voice.py")
    if not os.path.exists(os.path.join(HERE, "cubitch-hook.conf")) and not os.environ.get("CUBITCH_URL"):
        print("note: create", os.path.join(HERE, "cubitch-hook.conf"), "with url=... and token=... (see README)")


if __name__ == "__main__":
    sys.exit(main())
