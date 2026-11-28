# Forwards one Claude Code hook event to the Cubitch cube. Windows / PowerShell.
#
# Claude Code pipes the event JSON to stdin; this script posts it to the cube as it is.
# It never fails and never waits more than 2 seconds, so a cube that is switched off cannot slow
# Claude Code down or put errors into the transcript.
#
# Settings, either as environment variables or in cubitch-hook.conf next to this script
# (two lines: url=http://192.168.1.21  and  token=...):
#   CUBITCH_URL    base address of the cube
#   CUBITCH_TOKEN  the token from the cube's web page (Claude Code block) or the "claude" console command
$ErrorActionPreference = 'SilentlyContinue'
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
        $body = [Console]::In.ReadToEnd()
        if ($body) {
            $bytes = [Text.Encoding]::UTF8.GetBytes($body)
            $req = [Net.HttpWebRequest]::Create($url.TrimEnd('/') + '/api/claude')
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
