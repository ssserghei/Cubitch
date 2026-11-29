# Forwards one Claude Code hook event to the Cubitch cube. Windows / PowerShell.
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
# The answer is cached per working directory for 10 minutes, so git runs rarely.
#
# Settings, either as environment variables or in cubitch-hook.conf next to this script
# (two lines: url=http://192.168.1.21  and  token=...):
#   CUBITCH_URL    base address of the cube
#   CUBITCH_TOKEN  the token from the cube's web page (Claude Code block) or the "claude" console command
#   CUBITCH_SKIP   set to anything: this run is not reported at all
#
# The voice bridge's own `claude -p` runs (it sets CUBITCH_TALK) are not reported either: they are answers
# to a spoken question, not work sessions, and they would only clutter the cube's session list.
$ErrorActionPreference = 'SilentlyContinue'
if ($env:CUBITCH_TALK -or $env:CUBITCH_SKIP) { exit 0 }

function Get-ProjectName([string]$cwd) {
    if ($env:CUBITCH_PROJECT) { return $env:CUBITCH_PROJECT }
    if (-not $cwd) { return '' }
    $cacheDir = Join-Path $env:TEMP 'cubitch-hook-cache'
    $md5 = [Security.Cryptography.MD5]::Create()
    $key = [BitConverter]::ToString($md5.ComputeHash([Text.Encoding]::UTF8.GetBytes($cwd.ToLower()))).Replace('-', '')
    $cache = Join-Path $cacheDir "$key.txt"
    if ((Test-Path $cache) -and ((Get-Date) - (Get-Item $cache).LastWriteTime).TotalMinutes -lt 10) {
        return [IO.File]::ReadAllText($cache, [Text.Encoding]::UTF8).Trim()
    }
    $name = ''
    if (Get-Command git -ErrorAction SilentlyContinue) {
        $remote = (& git -C $cwd remote get-url origin 2>$null | Select-Object -First 1)
        if ($remote) { $name = ($remote.Trim().TrimEnd('/') -replace '\.git$', '') -replace '^.*[/:\\]', '' }
        if (-not $name) {
            $common = (& git -C $cwd rev-parse --path-format=absolute --git-common-dir 2>$null | Select-Object -First 1)
            if ($common) { $name = Split-Path (Split-Path $common.Trim() -Parent) -Leaf }
        }
    }
    if (-not $name) { $name = Split-Path $cwd.TrimEnd('\', '/') -Leaf }
    New-Item -ItemType Directory -Force $cacheDir | Out-Null
    [IO.File]::WriteAllText($cache, $name, (New-Object Text.UTF8Encoding $false))
    return $name
}

try {
    $url = $env:CUBITCH_URL
    $token = $env:CUBITCH_TOKEN
    $conf = Join-Path $PSScriptRoot 'cubitch-hook.conf'
    if ((-not $url -or -not $token) -and (Test-Path $conf)) {
        foreach ($line in Get-Content $conf) {
            if ($line -match '^\s*url\s*=\s*(.+?)\s*$' -and -not $url) { $url = $Matches[1] }
            if ($line -match '^\s*token\s*=\s*(.+?)\s*$' -and -not $token) { $token = $Matches[1] }
        }
    }
    if ($url) {
        $stdin = [Console]::OpenStandardInput()
        $reader = New-Object IO.StreamReader($stdin, [Text.Encoding]::UTF8)
        $body = $reader.ReadToEnd()
        if ($body) {
            $project = ''
            if ($body -match '"cwd"\s*:\s*("(?:[^"\\]|\\.)*")') {
                $project = Get-ProjectName (ConvertFrom-Json $Matches[1])
            }
            $bytes = [Text.Encoding]::UTF8.GetBytes($body)
            $target = $url.TrimEnd('/') + '/api/claude'
            if ($project) { $target += '?project=' + [Uri]::EscapeDataString($project) }
            $req = [Net.HttpWebRequest]::Create($target)
            $req.Method = 'POST'
            $req.ContentType = 'application/json'
            $req.Timeout = 2000
            $req.ReadWriteTimeout = 2000
            $req.Proxy = $null
            $req.Headers.Add('X-Cubitch-Token', $token)
            $stream = $req.GetRequestStream()
            $stream.Write($bytes, 0, $bytes.Length)
            $stream.Close()
            $req.GetResponse().Close()
        }
    }
} catch { }
exit 0
