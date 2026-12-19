#requires -Version 5.1
# Uses only synthetic files, a fake Scheduler object and process/health stubs.
. (Join-Path $PSScriptRoot 'Update-Bridge.ps1')
$dir = Join-Path $env:TEMP ('NiveaUpdateTest-' + [guid]::NewGuid().ToString('N'))
$pkg = Join-Path $dir 'package'
$old = Join-Path $dir 'installed'
$app = [pscustomobject]@{
    Root = $old; Backup = Join-Path $dir 'backup'; Key = 'Local\NiveaUpdateTest.' + [guid]::NewGuid().ToString('N')
    Task = [pscustomobject]@{ Enabled = $true }; SettingsDir = Join-Path $dir 'local'
}
function Assert-Test($ok, $message) { if (!$ok) { throw "FAIL: $message" } }
function Expect-Rejection([scriptblock]$action, $reason) {
    try { & $action | Out-Null } catch {
        if ($_.Exception.Message -notlike "*$reason*") { throw }
        return
    }
    throw "Expected rejection $reason."
}
function Hashes($root) {
    $h = @{}
    foreach ($f in $base.Keys) { $h[$f] = Get-CodeHash $root $f }
    $h
}
function Check-Files($hashes) {
    foreach ($f in $base.Keys) { Assert-Test ((Get-CodeHash $old $f) -eq $hashes[$f]) $f }
    Assert-Test ((Get-Content -LiteralPath (Join-Path $old 'settings.json')) -eq 'unchanged') 'local config'
}

$launch = [Threading.Mutex]::new($false, $app.Key + '.launch')
try {
    foreach ($root in $pkg, $old) {
        [void][IO.Directory]::CreateDirectory((Join-Path $root 'ble_transport'))
        foreach ($f in $base.Keys) {
            Set-Content -LiteralPath (Join-Path $root $f) -Encoding ascii -Value @("VERSION='0.1.14'", "# $root")
        }
    }
    foreach ($f in @($anchors.Keys)) {
        foreach ($root in $pkg, $old) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot $f) -Destination (Join-Path $root $f)
        }
    }
    $original = Hashes $old
    foreach ($f in @($base.Keys)) { $base[$f] = @($original[$f]) }
    Set-Content -LiteralPath (Join-Path $old 'settings.json') -Value 'unchanged' -Encoding ascii
    $manifest = foreach ($f in (@($base.Keys) + @($anchors.Keys) + @('Update-Bridge.cmd','Update-Bridge.ps1'))) {
        if (!$base.ContainsKey($f) -and !$anchors.ContainsKey($f)) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $f) -Destination $pkg }
        (Get-CodeHash $pkg $f) + '  ' + $f
    }
    $manifest | Set-Content -LiteralPath (Join-Path $pkg 'SHA256SUMS.txt') -Encoding ascii
    $candidate = Read-Package $pkg
    Add-Content -LiteralPath (Join-Path $pkg 'Update-Bridge.cmd') -Value 'changed'
    Expect-Rejection { Read-Package $pkg } 'Package checksum failed'
    Write-Output 'PASS manifest and tampering rejection'

    # The real launch chain can include two venv proxies in addition to
    # background.py, PowerShell and a Python Store interpreter.
    function Get-CimInstance($ClassName, $Filter) { $script:mockProcesses }
    function Get-NetTCPConnection($State) { $script:mockListeners }
    $instances = [pscustomobject]@{ Count=1 }
    $instances | Add-Member ScriptMethod Item { param($i) [pscustomobject]@{ EnginePID=100 } }
    $app.Task | Add-Member ScriptMethod GetInstances { param($i) $script:instances }
    $app.Task | Add-Member ScriptMethod Run { param($i) $script:instances.Count=1; ++$script:starts }
    $script:mockProcesses = foreach ($id in 100..104) {
        $cmd = switch($id) {
            100 { "$old\background.py" }
            101 { "$old\background.py" }
            102 { "$old\Start-NiveaBridge.ps1" }
            default { "bridge.py --stop-on-stdin --transport ble $($app.SettingsDir)\calendar.json" }
        }
        [pscustomobject]@{ ProcessId=$id; ParentProcessId=($id-1); CommandLine=$cmd }
    }
    $script:mockListeners = [pscustomobject]@{ LocalPort=8765; OwningProcess=104; LocalAddress='127.0.0.1' }
    Assert-Test (Get-BridgeState $app).Running 'nested launch tree'
    $script:mockListeners.OwningProcess=105
    Assert-Test (!(Get-BridgeState $app).Running) 'foreign listener'
    $instances.Count=0
    $script:mockListeners=@()
    Assert-Test (!(Get-BridgeState $app).Quiet) 'leftover children'
    $script:mockProcesses=@()
    Assert-Test (Get-BridgeState $app).Quiet 'released socket and child'
    Write-Output 'PASS five-process chain, foreign listener, lingering child and release'

    $script:starts = 0
    $script:probes = 0
    function Get-BridgeState($App) {
        if (!$App.Task.Enabled) { $script:instances.Count=0 }
        [pscustomobject]@{ Running = $App.Task.Enabled; Quiet = !$App.Task.Enabled }
    }
    function Test-LiveListener {
        ++$script:probes
        if ($script:failNext -and $script:starts -eq $script:failNext) {
            throw 'simulated startup failure'
        }
        $true
    }
    function Start-Sleep($Milliseconds) {}
    $CheckOnly = $true
    Invoke-Update $app $pkg $candidate
    Assert-Test (!$starts -and !(Test-Path -LiteralPath $app.Backup)) 'preflight must not write'
    $CheckOnly = $false
    Invoke-Update $app $pkg $candidate
    Check-Files $candidate
    Assert-Test ($starts -eq 1 -and $probes -eq 4 -and !$held) 'listener check twice and release mutex'
    Invoke-Update $app $pkg $candidate
    Assert-Test ($starts -eq 1) 'idempotence'
    $Rollback = $true
    Invoke-Update $app $pkg $candidate
    Check-Files $original
    Assert-Test ($starts -eq 2 -and $app.Task.Enabled) 'manual rollback'
    Write-Output 'PASS preflight, update, no-op, stable health, manual rollback, unchanged settings'
    $Rollback = $false
    $script:failNext = 3
    Expect-Rejection { Invoke-Update $app $pkg $candidate } 'Original service restored'
    Check-Files $original
    Assert-Test ($starts -eq 4 -and !$held -and $app.Task.Enabled) 'automatic rollback'
    Write-Output 'PASS simulated startup failure with verified automatic restoration'

    # Interrupted after replacing the first file with the task still disabled.
    [IO.File]::Copy((Join-Path $pkg 'ble_publisher.py'), (Join-Path $old 'ble_publisher.py'), $true)
    $app.Task.Enabled = $false
    $Rollback = $true
    Invoke-Update $app $pkg $candidate
    Check-Files $original
    Assert-Test ($starts -eq 5 -and $app.Task.Enabled) 'repair interrupted update'
    Add-Content -LiteralPath (Join-Path $old 'ble_publisher.py') -Value 'local change'
    Expect-Rejection { Invoke-Update $app $pkg $candidate } 'Unsupported revision'
    Copy-Item -LiteralPath (Join-Path $app.Backup 'ble_publisher.py') -Destination (Join-Path $old 'ble_publisher.py') -Force
    Add-Content -LiteralPath (Join-Path $old 'bridge.py') -Value 'local change'
    Expect-Rejection { Invoke-Update $app $pkg $candidate } 'Unsupported revision'
    Assert-Test ($starts -eq 5 -and $app.Task.Enabled) 'unknown files untouched'
    Write-Output 'PASS interrupted mixed files recovery and local edit preservation'
} finally {
    if ($script:held) { $launch.ReleaseMutex() }
    $launch.Dispose()
    if ([IO.Path]::GetDirectoryName($dir) -eq $env:TEMP.TrimEnd('\') -and
        [IO.Path]::GetFileName($dir) -match '^NiveaUpdateTest-[0-9a-f]{32}$' -and (Test-Path -LiteralPath $dir)) {
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}
