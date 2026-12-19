#requires -Version 5.1
[CmdletBinding()]
param([switch]$CheckOnly, [switch]$Rollback)
$ErrorActionPreference = 'Stop'

# POWER-OPT-FINAL: only replace the publisher. Verify both unchanged
# runtime anchors on disk and in the package, allowing Git LF or CRLF.
$base = @{
    'ble_publisher.py' = @('324aad5bd9b21cda5a7845aee86303a1772a6bb1852cf4bf7a6d7c501680b7aa','cae9af8cb29ea4390dbe1e573a4f8bbf908844600660464181443d50f86a6e41')
}
$anchors = @{
    'bridge.py' = @('1ad1dae47a425713c15cc5218d608b1f69dfa7be041dd20369e9c556c2675f10','011ee1a67e5e3da46ef7ac1053509c04ce1c9c104bf88171ff3b789cca7f6fdb')
    'ble_transport/transport.py' = @('bfb0138427883e54d40b398627655d67c5029bf41dcd0889f45544ce96ed5b8f','702061d1b7f8c3bef0a46fd14e76aaff83f2a05cbd82ef7608d2d8d871f8de74')
}
$script:held = $false

function Get-CodeHash($Root, $File) {
    $path = Join-Path $Root $File
    foreach ($item in $path, (Split-Path -Parent $path)) {
        if ((Get-Item -LiteralPath $item).Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Unexpected link for $File."
        }
    }
    (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash
}

function Assert-Baseline($Root) {
    foreach ($file in $anchors.Keys) {
        if ((Get-CodeHash $Root $file) -notin $anchors[$file]) {
            throw "Unsupported revision or local edits to $file. Nothing replaced."
        }
    }
}

function Read-Package($Root) {
    $hashes = @{}
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $Root 'SHA256SUMS.txt'))) {
        if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { throw 'Invalid package manifest.' }
        $name = $Matches[2].Replace('\','/')
        if ($hashes.ContainsKey($name)) { throw 'Duplicate manifest entry.' }
        $hashes[$name] = $Matches[1]
    }
    foreach ($file in (@($base.Keys) + @($anchors.Keys) + @('Update-Bridge.ps1','Update-Bridge.cmd'))) {
        if ((Get-CodeHash $Root $file) -ne $hashes[$file]) { throw "Package checksum failed for $file." }
    }
    Assert-Baseline $Root
    if (!(Select-String -LiteralPath (Join-Path $Root 'bridge.py') -Pattern "^VERSION='0\.1\.14'$" -Quiet)) {
        throw 'Expected Bridge 0.1.14.'
    }
    return $hashes
}

function Get-Deployment {
    $service = New-Object -ComObject Schedule.Service
    $service.Connect()
    $task = $service.GetFolder('\').GetTask('NiveaInk BLE Bridge')
    $def = $task.Definition
    $sid = $def.Principal.UserId
    if ($sid -notmatch '^S-1-') { $sid = [Security.Principal.NTAccount]::new($sid).Translate([Security.Principal.SecurityIdentifier]).Value }
    if ($sid -ne [Security.Principal.WindowsIdentity]::GetCurrent().User.Value -or
        $def.RegistrationInfo.Description -ne 'Nivea Ink BLE Bridge - per-user interactive background launcher' -or
        $def.Principal.LogonType -ne 3 -or $def.Principal.RunLevel -ne 0 -or $def.Actions.Count -ne 1 -or
        $def.Settings.MultipleInstances -ne 2) { throw 'Task identity or instance policy mismatch.' }
    $action = $def.Actions.Item(1)
    $dir = [IO.Path]::GetFullPath($action.WorkingDirectory).TrimEnd('\')
    if ($dir -eq $PSScriptRoot -or $action.Path -ne (Join-Path $dir '.venv\Scripts\pythonw.exe') -or
        $action.Arguments -notmatch '^-I -B "([^"]+)" "([^"]+\.json)"$' -or
        $Matches[1] -ne (Join-Path $dir 'background.py') -or !(Test-Path -LiteralPath $Matches[2] -PathType Leaf)) {
        throw 'Use the extracted update package separately from the existing BLE installation.'
    }
    $digest = [Security.Cryptography.SHA256]::Create()
    try { $id = [BitConverter]::ToString($digest.ComputeHash([Text.Encoding]::UTF8.GetBytes($dir.ToLowerInvariant()))).Replace('-','') }
    finally { $digest.Dispose() }
    [pscustomobject]@{
        Task = $task; Root = $dir; SettingsDir = Split-Path -Parent $Matches[2]
        Key = "Local\NiveaInk.$id"
        Backup = Join-Path $env:LOCALAPPDATA "NiveaInk\Backups\POWER-OPT-ADVANCED-01\$id"
    }
}

function Enter-Lock($Lock) {
    try { $Lock.WaitOne(0) } catch [Threading.AbandonedMutexException] { $true }
}

# Task Scheduler may only see the venv proxy. The actual TCP owner can be a
# python3.x.exe grandchild of another proxy. Follow parent links within session.
function Get-BridgeState($App) {
    $instances = $App.Task.GetInstances(0)
    $engine = if ($instances.Count -eq 1) { $instances.Item(1).EnginePID } else { 0 }
    $session = [Diagnostics.Process]::GetCurrentProcess().SessionId
    $all = @(Get-CimInstance Win32_Process -Filter "SessionId=$session AND (Name LIKE 'python%.exe' OR Name='powershell.exe')")
    $runner = [regex]::Escape((Join-Path $App.Root 'background.py'))
    $launcher = [regex]::Escape((Join-Path $App.Root 'Start-NiveaBridge.ps1'))
    $config = [regex]::Escape((Join-Path $App.SettingsDir 'calendar.json'))
    $related = @($all | Where-Object {
        $_.CommandLine -match $runner -or $_.CommandLine -match $launcher -or
        ($_.CommandLine -match 'bridge\.py --stop-on-stdin\b' -and $_.CommandLine -match $config)
    })
    $listeners = @(Get-NetTCPConnection -State Listen | Where-Object { $_.LocalPort -eq 8765 })
    $healthy = $false
    if ($engine -and $listeners.Count -eq 1 -and $listeners[0].LocalAddress -eq '127.0.0.1') {
        $child = $listeners[0].OwningProcess
        $linked = @{}
        while ($child -and !$linked.ContainsKey([int]$child)) {
            $p = $related | Where-Object { $_.ProcessId -eq $child } | Select-Object -First 1
            if (!$p) { break }
            if (!$linked.Count -and ($p.CommandLine -notmatch 'bridge\.py --stop-on-stdin\b' -or
                                    $p.CommandLine -notmatch '--transport ble\b')) { break }
            $linked[[int]$child] = $true
            if ($child -eq $engine) {
                $healthy = $p.CommandLine -match $runner -and $linked.Count -eq $related.Count
                break
            }
            $child = $p.ParentProcessId
        }
    }
    [pscustomobject]@{
        Running = $healthy
        Quiet = !$instances.Count -and !$related.Count -and !$listeners.Count
    }
}

# A real live listener must reject the unauthenticated health probe. No DPAPI
# material is read by the updater, even on a failed or redirected request.
function Test-LiveListener {
    $req = [Net.HttpWebRequest]::Create('http://127.0.0.1:8765/api/v1/health')
    $req.Proxy = $null
    $req.Timeout = 2000
    $req.AllowAutoRedirect = $false
    $resp = $null
    try {
        try { $resp = $req.GetResponse() }
        catch [Net.WebException] { $resp = $_.Exception.Response }
        return ($resp -and [int]$resp.StatusCode -eq 401 -and $resp.Headers['X-Nivea-Mode'] -eq 'live')
    } finally { if ($resp) { $resp.Close() } }
}

function Stop-OwnedBridge($App) {
    $App.Task.Enabled = $false
    $watch = [Diagnostics.Stopwatch]::StartNew()
    do {
        # The launcher's own stop event closes the child stdin and waits for
        # exit. Do this even when Scheduler already reports zero instances.
        $signal = $null
        try { $signal = [Threading.EventWaitHandle]::OpenExisting($App.Key + '.stop') }
        catch [Threading.WaitHandleCannotBeOpenedException] { }
        if ($signal) {
            try { [void]$signal.Set() } finally { $signal.Dispose() }
        }
        if ((Get-BridgeState $App).Quiet -and (Enter-Lock $launch)) {
            $script:held = $true
            return
        }
        Start-Sleep -Milliseconds 300
    } while ($watch.Elapsed.TotalSeconds -lt 50)
    throw 'Launcher, child, port or mutex remains busy. Refusing to start a second instance.'
}

function Start-OwnedBridge($App) {
    if ($script:held) { $launch.ReleaseMutex(); $script:held = $false }
    $App.Task.Enabled = $true
    if (!$App.Task.GetInstances(0).Count) { $null = $App.Task.Run($null) }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $passes = 0
    do {
        Start-Sleep -Milliseconds 700
        if ((Get-BridgeState $App).Running -and (Test-LiveListener)) {
            if (++$passes -ge 2) { return }
        } else { $passes = 0 }
    } while ($watch.Elapsed.TotalSeconds -lt 45)
    throw 'Updated task failed listener, process ownership or live-mode checks.'
}

function Save-Original($App, $File, $Hash) {
    $backup = Join-Path $App.Backup $File
    if (!(Test-Path -LiteralPath $backup)) {
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $backup))
        [IO.File]::Copy((Join-Path $App.Root $File), $backup, $false)
    }
    if ((Get-CodeHash $App.Backup $File) -ne $Hash) { throw "Backup mismatch for $File." }
}

function Install-Code($App, $Source, $Expected, $Other) {
    foreach ($file in $base.Keys) {
        $current = Get-CodeHash $App.Root $file
        if ($current -eq $Expected[$file]) { continue }
        if ($current -ne $Other[$file]) { throw "Unexpected runtime change for $file." }
        $dest = Join-Path $App.Root $file
        $temp = $dest + '.' + [guid]::NewGuid().ToString('N') + '.part'
        [IO.File]::Copy((Join-Path $Source $file), $temp, $false)
        try {
            if ((Get-FileHash -LiteralPath $temp).Hash -ne $Expected[$file]) { throw "Staging mismatch for $file." }
            [IO.File]::Replace($temp, $dest, [NullString]::Value)
        } finally { if (Test-Path -LiteralPath $temp) { [IO.File]::Delete($temp) } }
    }
    foreach ($file in $base.Keys) {
        if ((Get-CodeHash $App.Root $file) -ne $Expected[$file]) { throw "Installed code mismatch for $file." }
    }
}

function Invoke-Update($App, $Package, $Candidate) {
    Assert-Baseline $App.Root
    $original = @{}
    $needsChange = $false
    foreach ($file in $base.Keys) {
        $actual = Get-CodeHash $App.Root $file
        $save = Join-Path $App.Backup $file
        $original[$file] = if (Test-Path -LiteralPath $save) { Get-CodeHash $App.Backup $file } else { $actual }
        if ($original[$file] -notin $base[$file] -or $actual -notin @($original[$file],$Candidate[$file])) {
            throw "Unsupported revision or local edits to $file. Nothing replaced."
        }
        if ($Rollback -and $actual -ne $original[$file] -and !(Test-Path -LiteralPath $save)) {
            throw 'Original backup is missing.'
        }
        if ($Rollback) { $needsChange = $needsChange -or ($actual -ne $original[$file]) }
        else { $needsChange = $needsChange -or ($actual -ne $Candidate[$file]) }
    }
    $initial = Get-BridgeState $App
    if (!$Rollback -and (!$App.Task.Enabled -or !$initial.Running -or !(Test-LiveListener))) {
        throw 'Expected one running live BLE task and its loopback listener. No changes made.'
    }
    if ($Rollback -and !$initial.Running -and !$initial.Quiet) {
        throw 'Unexpected task or listener. Refusing to overwrite a running instance.'
    }
    if ($CheckOnly) { Write-Output "Preflight OK. Changes needed: $needsChange"; return }
    if (!$needsChange -and $initial.Running) { Write-Output 'Already at requested revision.'; return }

    $wasEnabled = $App.Task.Enabled
    try { Stop-OwnedBridge $App }
    catch { $App.Task.Enabled = $wasEnabled; throw }
    $changed = $false
    try {
        if (!$Rollback) {
            foreach ($file in $base.Keys) { Save-Original $App $file $original[$file] }
            $changed = $true
            Install-Code $App $Package $Candidate $original
        } else {
            $changed = $true
            Install-Code $App $App.Backup $original $Candidate
        }
        Start-OwnedBridge $App
    } catch {
        $reason = $_.Exception.Message
        if ($Rollback) { throw "Rollback incomplete. Preserve backup $($App.Backup). $reason" }
        if (!$script:held) { Stop-OwnedBridge $App }
        if ($changed) { Install-Code $App $App.Backup $original $Candidate }
        Start-OwnedBridge $App
        throw "Update aborted. Original service restored. $reason"
    }
    Write-Output "PASS: release files verified, one live BLE task and listener. Backup: $($App.Backup)"
}

if ($MyInvocation.InvocationName -ne '.') {
    $packageHashes = Read-Package $PSScriptRoot
    $app = Get-Deployment
    $updater = [Threading.Mutex]::new($false, $app.Key + '.update')
    $launch = [Threading.Mutex]::new($false, $app.Key + '.launch')
    $owner = $false
    try {
        $owner = Enter-Lock $updater
        if (!$owner) { throw 'Another Bridge update is already running.' }
        Invoke-Update $app $PSScriptRoot $packageHashes
    } finally {
        if ($script:held) { $launch.ReleaseMutex() }
        if ($owner) { $updater.ReleaseMutex() }
        $launch.Dispose()
        $updater.Dispose()
    }
}
