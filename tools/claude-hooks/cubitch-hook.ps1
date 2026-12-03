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
#   CUBITCH_URL    base address of the cube; several devices separated by spaces or commas
#   CUBITCH_TOKEN  the token from the cube's web page (Claude Code block) or the "claude" console command
#   CUBITCH_SKIP   set to anything: this run is not reported at all
#
# Several devices (the cube, the Koteach cat, ...) get every event at the same time: repeat url= in
# cubitch-hook.conf, each followed by its own token= line. A url= without a token= of its own uses the first
# token. All devices are posted to in parallel, so the whole run still ends within about 2 seconds.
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

# The devices to post to: @{url; token} each. Environment variables win over the file.
function Get-Devices {
    $devices = New-Object System.Collections.ArrayList
    $firstToken = $env:CUBITCH_TOKEN
    if ($env:CUBITCH_URL) {
        foreach ($u in ($env:CUBITCH_URL -split '[\s,;]+')) { if ($u) { [void]$devices.Add(@{ url = $u; token = $null }) } }
    }
    $conf = Join-Path $PSScriptRoot 'cubitch-hook.conf'
    if (Test-Path $conf) {
        $fromFile = $devices.Count -eq 0
        foreach ($line in Get-Content $conf) {
            if ($line -match '^\s*url\s*=\s*(.+?)\s*$') {
                if ($fromFile) { [void]$devices.Add(@{ url = $Matches[1]; token = $null }) }
            } elseif ($line -match '^\s*token\s*=\s*(.+?)\s*$') {
                if (-not $firstToken) { $firstToken = $Matches[1] }
                if ($fromFile -and $devices.Count -and -not $devices[$devices.Count - 1].token) { $devices[$devices.Count - 1].token = $Matches[1] }
            }
        }
    }
    if ($env:CUBITCH_TOKEN) { foreach ($d in $devices) { $d.token = $env:CUBITCH_TOKEN } }
    foreach ($d in $devices) { if (-not $d.token) { $d.token = $firstToken } }
    return ,$devices
}

try {
    $devices = Get-Devices
    if ($devices.Count) {
        $stdin = [Console]::OpenStandardInput()
        $reader = New-Object IO.StreamReader($stdin, [Text.Encoding]::UTF8)
        $body = $reader.ReadToEnd()
        if ($body) {
            $project = ''
            if ($body -match '"cwd"\s*:\s*("(?:[^"\\]|\\.)*")') {
                # wrapped in an object: Windows PowerShell 5.1 unescapes a bare JSON string twice and fails on C:\x
                $project = Get-ProjectName (ConvertFrom-Json ('{"v":' + $Matches[1] + '}')).v
            }
            $bytes = [Text.Encoding]::UTF8.GetBytes($body)
            # One request per device, all started at once; whatever has not answered after 2 s is dropped.
            $pending = @()
            foreach ($d in $devices) {
                $target = $d.url.TrimEnd('/') + '/api/claude'
                if ($project) { $target += '?project=' + [Uri]::EscapeDataString($project) }
                $req = [Net.HttpWebRequest]::Create($target)
                $req.Method = 'POST'
                $req.ContentType = 'application/json'
                $req.ContentLength = $bytes.Length
                $req.Timeout = 2000
                $req.Proxy = $null
                $req.Headers.Add('X-Cubitch-Token', [string]$d.token)
                $pending += @{ req = $req; ar = $req.BeginGetRequestStream($null, $null); resp = $null; done = $false }
            }
            # Each request is moved on as soon as its step completes, so a device that is switched off cannot
            # hold up the others; whatever is still unfinished after 2 s is dropped.
            $deadline = (Get-Date).AddMilliseconds(2000)
            while ((Get-Date) -lt $deadline) {
                $busy = $false
                foreach ($p in $pending) {
                    if ($p.done) { continue }
                    if (-not $p.resp) {
                        if ($p.ar.IsCompleted) {
                            try {
                                $stream = $p.req.EndGetRequestStream($p.ar)
                                $stream.Write($bytes, 0, $bytes.Length)
                                $stream.Close()
                                $p.resp = $p.req.BeginGetResponse($null, $null)
                            } catch { $p.done = $true; continue }
                        }
                        $busy = $true
                    } elseif ($p.resp.IsCompleted) {
                        try { $p.req.EndGetResponse($p.resp).Close() } catch { }
                        $p.done = $true
                    } else { $busy = $true }
                }
                if (-not $busy) { break }
                Start-Sleep -Milliseconds 15
            }
            foreach ($p in $pending) { if (-not $p.done) { $p.req.Abort() } }
        }
    }
} catch { }
exit 0
