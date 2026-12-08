[CmdletBinding()]
param(
    [Parameter(Position=0)][ValidateSet('Install','Uninstall','Status','Start','Stop','Restart')]
    [string]$Action = 'Status',
    [string]$Settings = (Join-Path $env:LOCALAPPDATA 'NiveaInk\Bridge\settings.json')
)
$ErrorActionPreference = 'Stop'
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$name = 'NiveaInk BLE Bridge'
$description = 'Nivea Ink BLE Bridge - per-user interactive background launcher'
$pythonw = Join-Path $PSScriptRoot '.venv\Scripts\pythonw.exe'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$runner = Join-Path $PSScriptRoot 'background.py'
$launcher = Join-Path $PSScriptRoot 'Start-NiveaBridge.ps1'
$service = New-Object -ComObject Schedule.Service
$service.Connect()
$folder = $service.GetFolder('\')
try { $task = $folder.GetTask($name) } catch {
    if ($_.Exception.GetBaseException().HResult -ne -2147024894) { throw }
    $task = $null
}
if ($task) {
    $installed = $task.Definition
    if ($installed.RegistrationInfo.Description -ne $description -or $installed.Actions.Count -ne 1 -or
        $installed.Actions.Item(1).Path -ne $pythonw -or
        $installed.Actions.Item(1).WorkingDirectory -ne $PSScriptRoot) {
        throw 'Existing task belongs to another installation. Manage it from its original directory.'
    }
}
function Get-BridgeProcesses {
    @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object {
        $_.CommandLine -match 'bridge\.py --stop-on-stdin'
    })
}
function Get-PortOwner {
    $listener = Get-NetTCPConnection -LocalPort 8765 -State Listen -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($listener) { return $listener.OwningProcess }
    return $null
}
function Show-RecentLogs {
    $folderPath = Split-Path -Parent ([IO.Path]::GetFullPath($Settings))
    foreach ($file in 'background.log', 'bridge.log') {
        $path = Join-Path $folderPath ('logs\' + $file)
        if (Test-Path -LiteralPath $path) {
            Write-Output "--- $path (last 5) ---"
            Get-Content -LiteralPath $path -Tail 5
        }
    }
}
function Stop-ManagedTask {
    $task.Enabled = $false
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    while ($task.GetInstances(0).Count -gt 0) {
        try { & $launcher -Stop } catch {
            if ($_.Exception.Message -ne 'This Bridge launcher is not running.') { throw }
        }
        if ($deadline.Elapsed.TotalSeconds -gt 45) { throw 'Graceful stop timed out; task remains disabled.' }
        Start-Sleep -Milliseconds 250
    }
    $deadline.Restart()
    while ($null -ne (Get-PortOwner) -and $deadline.Elapsed.TotalSeconds -lt 10) {
        Start-Sleep -Milliseconds 250
    }
    if ($null -ne (Get-PortOwner)) { throw 'Bridge process is still listening on port 8765; inspect logs.' }
}
if ($Action -eq 'Install') {
    foreach ($file in $pythonw, $runner, $launcher, $Settings) {
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
            throw "Required file missing: $file. Run setup.bat and verify settings."
        }
    }
    $config = (Get-Item -LiteralPath $Settings).FullName
    $arguments = '-I -B "' + $runner + '" "' + $config + '"'
    Push-Location $PSScriptRoot
    try {
        & $python -B -c 'import bridge, ble_transport' | Out-Null
        if ($LASTEXITCODE) { throw 'Bridge dependency preflight failed. Run setup.bat.' }
    } finally { Pop-Location }
    $definition = $service.NewTask(0)
    $definition.RegistrationInfo.Description = $description
    $definition.Principal.UserId = $sid
    $definition.Principal.LogonType = 3 # InteractiveToken: requires the signed-in user session for BLE.
    $definition.Principal.RunLevel = 0 # LeastPrivilege.
    $logon = $definition.Triggers.Create(9) # Logon.
    $logon.UserId = $sid
    $logon.Delay = 'PT30S' # Let the Bluetooth radio and user session settle.
    $recovery = $definition.Triggers.Create(1) # Time, periodic liveness.
    $recovery.StartBoundary = [DateTimeOffset]::Now.AddMinutes(2).ToString("yyyy-MM-dd'T'HH:mm:sszzz")
    $recovery.Repetition.Interval = 'PT5M'
    $exec = $definition.Actions.Create(0)
    $exec.Path = $pythonw
    $exec.Arguments = $arguments
    $exec.WorkingDirectory = $PSScriptRoot
    $options = $definition.Settings
    $options.MultipleInstances = 2 # IgnoreNew: never run two Publisher instances.
    $options.ExecutionTimeLimit = 'PT0S'
    $options.DisallowStartIfOnBatteries = $false
    $options.StopIfGoingOnBatteries = $false
    $options.StartWhenAvailable = $true
    $options.RestartInterval = 'PT1M'
    $options.RestartCount = 10
    $options.RunOnlyIfIdle = $false
    $options.IdleSettings.StopOnIdleEnd = $false
    $options.IdleSettings.RestartOnIdle = $false
    $null = $folder.RegisterTaskDefinition($name, $definition, 6, $sid, $null, 3)
    $task = $folder.GetTask($name)
    $task.Enabled = $true
    Write-Output "Installed '$name'. Start with: .\Manage-NiveaBleBridge.ps1 Start"
    return
}
if (!$task) {
    if ($Action -in @('Status', 'Uninstall', 'Stop')) { Write-Output "Task '$name' is not installed."; return }
    throw "Task '$name' is not installed. Run Install first."
}
switch ($Action) {
    'Status' {
        $states = @('Unknown','Disabled','Queued','Ready','Running')
        $info = $task.GetInstances(0)
        Write-Output ("Task: {0}" -f $name)
        Write-Output ("State: {0}; enabled: {1}; instances: {2}; last result: {3}; last run: {4}" -f
            $states[[int]$task.State], $task.Enabled, $info.Count, $task.LastTaskResult, $task.LastRunTime)
        $owner = Get-PortOwner
        Write-Output ("Port 8765 owner: {0}" -f $(if ($null -eq $owner) { 'free' } else { $owner }))
        $bridge = Get-BridgeProcesses
        if ($bridge) {
            $bridge | Select-Object ProcessId, ParentProcessId, Name, CreationDate | Format-Table -AutoSize
        } else { Write-Output 'Bridge child: none' }
        Show-RecentLogs
    }
    'Start' {
        $owner = Get-PortOwner
        if ($null -ne $owner) { throw "Port 8765 is already in use by PID $owner; stop the existing Bridge first." }
        $task.Enabled = $true
        if ($task.GetInstances(0).Count -eq 0) { $null = $task.Run($null) }
        Write-Output "Start requested. Check with: .\Manage-NiveaBleBridge.ps1 Status"
    }
    'Stop' {
        Stop-ManagedTask
        Write-Output 'Stopped. Automatic startup paused until Start.'
    }
    'Restart' {
        Stop-ManagedTask
        $task.Enabled = $true
        if ($task.GetInstances(0).Count -eq 0) { $null = $task.Run($null) }
        Write-Output 'Restart requested. Check with: .\Manage-NiveaBleBridge.ps1 Status'
    }
    'Uninstall' {
        Stop-ManagedTask
        $folder.DeleteTask($name, 0)
        Write-Output "Uninstalled '$name'. Configuration and logs were kept."
    }
}
