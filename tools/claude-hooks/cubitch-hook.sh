#!/bin/sh
# Forwards one Claude Code hook event to the Cubitch cube. Linux / macOS / Git Bash (needs curl).
#
# Claude Code pipes the event JSON to stdin; this script posts it to the cube as it is, plus the project
# name. It never fails and never waits more than 2 seconds for the cube, so a cube that is switched off
# cannot slow Claude Code down or put errors into the transcript.
#
# Project name, first that works:
#   1. CUBITCH_PROJECT environment variable
#   2. repository name of the git remote "origin" (the same for every worktree of a repository)
#   3. folder of the main git worktree
#   4. last folder of the session's working directory
#
# Settings, either as environment variables or in cubitch-hook.conf next to this script
# (two lines: url=http://192.168.1.21  and  token=...):
#   CUBITCH_URL    base address of the cube
#   CUBITCH_TOKEN  the token from the cube's web page (Claude Code block) or the "claude" console command
#   CUBITCH_SKIP   set to anything: this run is not reported at all
#
# The voice bridge's own `claude -p` runs (it sets CUBITCH_TALK) are not reported either: they are answers
# to a spoken question, not work sessions, and they would only clutter the cube's session list.
[ -z "$CUBITCH_TALK$CUBITCH_SKIP" ] || exit 0
conf="$(dirname "$0")/cubitch-hook.conf"
if [ -f "$conf" ]; then
  [ -n "$CUBITCH_URL" ] || CUBITCH_URL=$(sed -n 's/^[[:space:]]*url[[:space:]]*=[[:space:]]*//p' "$conf" | tr -d '\r' | head -n 1)
  [ -n "$CUBITCH_TOKEN" ] || CUBITCH_TOKEN=$(sed -n 's/^[[:space:]]*token[[:space:]]*=[[:space:]]*//p' "$conf" | tr -d '\r' | head -n 1)
fi
[ -n "$CUBITCH_URL" ] || exit 0

body=$(cat)
project="$CUBITCH_PROJECT"
if [ -z "$project" ]; then
  cwd=$(printf '%s' "$body" | sed -n 's/.*"cwd"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' | head -n 1 | sed 's/\\\\/\\/g')
  if [ -n "$cwd" ]; then
    if command -v git >/dev/null 2>&1; then
      remote=$(git -C "$cwd" remote get-url origin 2>/dev/null | head -n 1)
      [ -n "$remote" ] && project=$(printf '%s' "$remote" | sed 's#/*$##; s#\.git$##; s#^.*[/:]##')
      if [ -z "$project" ]; then
        common=$(git -C "$cwd" rev-parse --path-format=absolute --git-common-dir 2>/dev/null | head -n 1)
        [ -n "$common" ] && project=$(basename "$(dirname "$common")")
      fi
    fi
    [ -n "$project" ] || project=$(basename "$cwd")
  fi
fi

printf '%s' "$body" | curl -s -m 2 -o /dev/null \
  -H "X-Cubitch-Token: $CUBITCH_TOKEN" -H "X-Cubitch-Project: $project" -H "Content-Type: application/json" \
  --data-binary @- "${CUBITCH_URL%/}/api/claude" >/dev/null 2>&1
exit 0
