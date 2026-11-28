#!/bin/sh
# Forwards one Claude Code hook event to the Cubitch cube. Linux / macOS / Git Bash (needs curl).
#
# Claude Code pipes the event JSON to stdin; this script posts it to the cube as it is.
# It never fails and never waits more than 2 seconds, so a cube that is switched off cannot slow
# Claude Code down or put errors into the transcript.
#
# Settings, either as environment variables or in cubitch-hook.conf next to this script
# (two lines: url=http://192.168.1.21  and  token=...):
#   CUBITCH_URL    base address of the cube
#   CUBITCH_TOKEN  the token from the cube's web page (Claude Code block) or the "claude" console command
conf="$(dirname "$0")/cubitch-hook.conf"
if [ -f "$conf" ]; then
  [ -n "$CUBITCH_URL" ] || CUBITCH_URL=$(sed -n 's/^[[:space:]]*url[[:space:]]*=[[:space:]]*//p' "$conf" | tr -d '\r' | head -n 1)
  [ -n "$CUBITCH_TOKEN" ] || CUBITCH_TOKEN=$(sed -n 's/^[[:space:]]*token[[:space:]]*=[[:space:]]*//p' "$conf" | tr -d '\r' | head -n 1)
fi
[ -n "$CUBITCH_URL" ] || exit 0
curl -s -m 2 -o /dev/null \
  -H "X-Cubitch-Token: $CUBITCH_TOKEN" -H "Content-Type: application/json" \
  --data-binary @- "${CUBITCH_URL%/}/api/claude" >/dev/null 2>&1
exit 0
