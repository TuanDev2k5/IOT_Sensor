# Run locally in PowerShell; the secret is hidden while entered and never logged.
$ErrorActionPreference = 'Stop'
$keyPath = Join-Path $PSScriptRoot 'cloud_write_key.local.txt'
Write-Host 'Supabase > Settings > API Keys: copy a Secret key (sb_secret_...) or legacy service_role.'
Write-Host 'Only the Python backend uses this key. Do not paste it into HTML or send it in chat.'
$secureKey = Read-Host 'Paste the Cloud write key (input hidden)' -AsSecureString
$plainKey = [System.Net.NetworkCredential]::new('', $secureKey).Password.Trim()
$valid = $plainKey -match '^sb_secret_[A-Za-z0-9_-]+$' -and $plainKey.Length -gt 20 -and ([regex]::Matches($plainKey, 'sb_secret_').Count -eq 1)
if (-not $valid) {
    try {
        if ($plainKey -notmatch '^[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+$') {
            throw 'Invalid JWT shape (possibly pasted twice).'
        }
        $payload = $plainKey.Split('.')[1].Replace('-', '+').Replace('_', '/')
        $payload = $payload.PadRight($payload.Length + ((4 - $payload.Length % 4) % 4), '=')
        $claims = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($payload)) | ConvertFrom-Json
        $valid = $claims.role -eq 'service_role'
        $config = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'backend_config.json') -Raw | ConvertFrom-Json
        $projectHost = ([uri]$config.supabase.url).Host
        $valid = $valid -and $claims.ref -eq $projectHost.Split('.')[0]
        $nowEpoch = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
        $valid = $valid -and $claims.exp -gt $nowEpoch
    } catch { $valid = $false }
}
if (-not $valid) { throw 'Invalid key, duplicated paste, wrong project, or expired token. No file was written. Paste exactly one Secret/service_role key.' }
[IO.File]::WriteAllText($keyPath, $plainKey, [Text.UTF8Encoding]::new($false))
$plainKey = $null
Write-Host 'Saved backend_db/cloud_write_key.local.txt (ignored by Git). Restart the backend.'
