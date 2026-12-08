[CmdletBinding()]
param([string]$Settings = (Join-Path $env:LOCALAPPDATA 'NiveaInk\Bridge\settings.json'),
      [switch]$Loopback, [switch]$CheckOnly, [switch]$Stop, [switch]$Background)
$ErrorActionPreference = 'Stop'
$explicitSettings = $PSBoundParameters.ContainsKey('Settings')

function Select-TrustedAddress($Config, $Profiles, $Adapters, $Addresses) {
    if (!$Config.profileName -or !$Config.interfaceGuid) { throw 'Trusted WLAN profile and interface GUID are required.' }
    $trustedGuid = [guid]::Empty
    if (![guid]::TryParse([string]$Config.interfaceGuid, [ref]$trustedGuid) -or $trustedGuid -eq [guid]::Empty) {
        throw 'Invalid trusted WLAN interface GUID.'
    }
    $adapter = @($Adapters | Where-Object {
        $adapterGuid = [guid]::Empty
        [guid]::TryParse([string]$_.InterfaceGuid, [ref]$adapterGuid) -and
        $adapterGuid -eq $trustedGuid -and $_.Status -eq 'Up' -and
        [int]$_.NdisPhysicalMedium -in @(1,9)
    })
    if ($adapter.Count -ne 1) { throw 'Saved WLAN adapter is unavailable.' }
    $profile = @($Profiles | Where-Object {
        $_.InterfaceIndex -eq $adapter[0].ifIndex -and $_.Name -ceq $Config.profileName
    })
    if ($profile.Count -ne 1) { throw 'Trusted network profile does not match. LAN startup stopped.' }
    $ips = @($Addresses | Where-Object {
        $_.InterfaceIndex -eq $adapter[0].ifIndex -and $_.AddressState -eq 'Preferred' -and
        !$_.SkipAsSource -and $_.IPAddress -match '^(10\.|192\.168\.|172\.(1[6-9]|2[0-9]|3[01])\.)'
    })
    if ($ips.Count -ne 1) { throw 'Expected one usable private IPv4 on the trusted WLAN.' }
    return $ips[0].IPAddress
}

function Resolve-CodexCommand {
    $command = Get-Command codex.cmd -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    if ($env:APPDATA) {
        $npm = Join-Path $env:APPDATA 'npm\codex.cmd'
        if (Test-Path -LiteralPath $npm -PathType Leaf) { return $npm }
    }
    $command = Get-Command codex.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    throw 'Codex CLI not found. Install the CLI or make codex.cmd or codex.exe available.'
}

function Get-CurrentTrustedAddress($Config) {
    Select-TrustedAddress $Config (Get-NetConnectionProfile) (Get-NetAdapter -Physical) (Get-NetIPAddress -AddressFamily IPv4)
}

function Wait-TrustedAddress($Config) {
    $waiting = $false
    while ($true) {
        try { return (Get-CurrentTrustedAddress $Config) } catch {
            if (!$Background -or $CheckOnly -or $_.Exception.Message -match 'GUID are required|Invalid trusted WLAN') { throw }
            if (!$waiting) { Write-Host 'NIVEA:waiting-wlan'; $waiting = $true }
            if ($stopSignal.WaitOne(30000)) { return }
        }
    }
}

function Start-Nivea {
    if (Test-Path -LiteralPath $Settings -PathType Leaf) {
        $cfg = Get-Content -Raw -LiteralPath $Settings | ConvertFrom-Json
    } elseif ($explicitSettings) {
        throw 'Specified settings file is missing.'
    } else {
        $cfg = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'settings.example.json') | ConvertFrom-Json
        $cfg.mode = 'loopback'
        Write-Host 'No saved trusted WLAN. Starting in loopback mode.'
    }
    if ($cfg.runtimeDirectory) {
        $runtime = $cfg.runtimeDirectory
    } else {
        $candidates = @($PSScriptRoot, (Join-Path $env:LOCALAPPDATA 'NiveaInk/Bridge'),
            (Join-Path $PSScriptRoot '../../../work/m5/Nivea-Bridge-V0.1'))
        $runtime = $candidates | Where-Object {
            (Test-Path -LiteralPath (Join-Path $_ '.venv/Scripts/python.exe')) -and
            (Test-Path -LiteralPath (Join-Path $_ '.pairing-key.dpapi'))
        } | Select-Object -First 1
        if (!$runtime) { throw 'Set runtimeDirectory in local settings to the original paired Bridge directory.' }
    }
    # setup.bat installs this release's dependencies beside its source.
    $python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
    if (!(Test-Path -LiteralPath $python -PathType Leaf)) {
        $python = Join-Path $runtime '.venv\Scripts\python.exe'
    }
    $dpapi = Join-Path $runtime '.pairing-key.dpapi'
    foreach ($f in @($python,$dpapi)) { if (!(Test-Path -LiteralPath $f -PathType Leaf)) { throw 'Runtime or existing DPAPI pairing file missing.' } }
    if ($cfg.mode -notin @('lan','loopback')) { throw 'Select lan or loopback explicitly in settings.' }
    $transport = if ($null -ne $cfg.transportMode) { [string]$cfg.transportMode } else { 'ble' }
    if ($transport -notin @('ble','http')) { throw 'transportMode must be ble or http.' }
    $address = '127.0.0.1'
    # BLE mode publishes the device data over BLE and keeps HTTP diagnostics on
    # loopback only. The legacy LAN data listener is explicit HTTP mode.
    if ($transport -eq 'ble') {
        if ($cfg.lanDiagnostics -eq $true) {
            throw 'BLE transport cannot enable lanDiagnostics; use transportMode http for the legacy Wi-Fi path.'
        }
    } elseif (!$Loopback -and $cfg.mode -eq 'lan' -and $cfg.lanDiagnostics -eq $true) {
        $address = Wait-TrustedAddress $cfg
        if (!$address) { return }
    }
    $port = if ($null -ne $cfg.port) { [int]$cfg.port } else { 8765 }
    if ($port -lt 1 -or $port -gt 65535) { throw 'Invalid TCP port.' }
    # OS bind probes catch wildcard listeners and other applications. The server
    # owns the final bind and reports failure if another process wins the race.
    $probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Parse($address),$port)
    $probe.ExclusiveAddressUse = $true
    try { $probe.Start() } catch { throw 'Port unavailable. Check for an existing Bridge.' } finally { $probe.Stop() }
    $exe = Resolve-CodexCommand
    $secret = (Get-Content -Raw -LiteralPath $dpapi).Trim() | ConvertTo-SecureString
    try {
        $key = [Net.NetworkCredential]::new('', $secret).Password
        if ($key -cnotmatch '^[A-Za-z0-9_-]{24,128}$') { throw 'Invalid local pairing configuration.' }
        $arguments = ' -B bridge.py --stop-on-stdin --account --timezone UTC --codex-exe "' + $exe + '" --port ' + $port + ' --transport ' + $transport
        if ($cfg.assumeMissingZero -isnot [bool]) { throw 'Set assumeMissingZero explicitly to true or false.' }
        $weatherDir = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Settings))) 'weather'
        $arguments += ' --weather-dir "' + $weatherDir + '"'
        $calendarConfig = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Settings))) 'calendar.json'
        $arguments += ' --calendar-config "' + $calendarConfig + '"'
        $newsConfig = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Settings))) 'news.json'
        $arguments += ' --news-config "' + $newsConfig + '"'
        # GitHub previously relied on bridge.py's LOCALAPPDATA default. Launcher
        # child environments may not include LOCALAPPDATA, so pass it explicitly
        # like the other config paths.
        $githubConfig = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Settings))) 'github.json'
        $arguments += ' --github-config "' + $githubConfig + '"'
        if ($cfg.assumeMissingZero) { $arguments += ' --assume-missing-zero' }
        if ($address -ne '127.0.0.1') { $arguments += ' --lan --bind ' + $address }
        if ($CheckOnly) {
            Push-Location $PSScriptRoot
            try {
                if ($transport -eq 'ble') {
                    & $python -B -c 'import bridge, ble_transport' | Out-Null
                } else {
                    & $python -B -c 'import bridge' | Out-Null
                }
                if ($LASTEXITCODE) { throw 'Bridge dependency preflight failed. Run setup.bat in this release directory.' }
            } finally { Pop-Location }
            Write-Host "PASS: configuration, local key, port and Python $transport dependencies."; return
        }
        $start = [Diagnostics.ProcessStartInfo]::new()
        $start.FileName = $python
        $start.WorkingDirectory = $PSScriptRoot
        $start.Arguments = $arguments
        $start.RedirectStandardInput = $true
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $Background.IsPresent
        # ProcessStartInfo.EnvironmentVariables is initialized lazily on some
        # Windows PowerShell/.NET combinations; touch it before the first index
        # assignment or the launcher fails with "Cannot index into a null array".
        $null = $start.EnvironmentVariables
        $start.EnvironmentVariables['NIVEA_BRIDGE_PAIRING_KEY'] = $key
        if ($transport -eq 'ble') {
            Write-Host "Bridge BLE transport active on startup. Diagnostics at http://${address}:$port/. Ctrl+C stops."
        } else {
            Write-Host "Bridge HTTP/Wi-Fi transport active on startup. Data at http://${address}:$port/. Ctrl+C stops."
        }
        $child = [Diagnostics.Process]::Start($start)
        try {
            if ($Background) { Write-Host 'NIVEA:child-started' }
            $networkTimer = [Diagnostics.Stopwatch]::StartNew()
            while (!$child.WaitForExit(250)) {
                if ($stopSignal.WaitOne(0)) { break }
                if ($Background -and $address -ne '127.0.0.1' -and $networkTimer.Elapsed.TotalSeconds -ge 30) {
                    $networkTimer.Restart()
                    try { $stillTrusted = (Get-CurrentTrustedAddress $cfg) -eq $address } catch { $stillTrusted = $false }
                    if (!$stillTrusted) { throw 'Background trusted WLAN changed.' }
                }
            }
            if ($child.HasExited -and ($child.ExitCode -or ($Background -and !$stopSignal.WaitOne(0)))) {
                throw 'Bridge exited with an error.'
            }
        } finally {
            if (!$child.HasExited) {
                $child.StandardInput.WriteLine('stop')
                $child.StandardInput.Close()
                if (!$child.WaitForExit(16000)) { $child.Kill(); $child.WaitForExit() }
            }
            $child.Dispose()
        }
    } finally { $key = $null; $secret.Dispose() }
}
if ($MyInvocation.InvocationName -ne '.') {
    if ($CheckOnly) { Start-Nivea; return }
    $digest = [Security.Cryptography.SHA256]::Create()
    try { $folderID = [BitConverter]::ToString($digest.ComputeHash([Text.Encoding]::UTF8.GetBytes($PSScriptRoot.ToLowerInvariant()))).Replace('-','') } finally { $digest.Dispose() }
    $name = "Local\NiveaInk.$folderID"
    if ($Stop) {
        try { $signal = [Threading.EventWaitHandle]::OpenExisting("$name.stop") }
        catch { throw 'This Bridge launcher is not running.' }
        try { $null = $signal.Set() } finally { $signal.Dispose() }; return
    }
    $gate = [Threading.Mutex]::new($false, "$name.launch")
    $owned = $false
    try {
        try { $owned = $gate.WaitOne(0) } catch [Threading.AbandonedMutexException] { $owned = $true }
        if (!$owned) { throw 'Bridge launcher already running in this session.' }
        $stopSignal = [Threading.EventWaitHandle]::new($false, [Threading.EventResetMode]::ManualReset, "$name.stop")
        try {
            Start-Nivea
            if ($Background) { Write-Host 'NIVEA:stopped' }
        } catch {
            if ($Background) {
                $reason = switch -Regex ($_.Exception.Message) {
                    '^Port unavailable' { 'port-in-use'; break }
                    '^Background trusted WLAN changed' { 'wlan-changed'; break }
                    '^Bridge exited with an error' { 'child-exited'; break }
                    'DPAPI|pairing|Key not valid' { 'pairing-unavailable'; break }
                    'Codex CLI' { 'cli-unavailable'; break }
                    default { 'startup-failed' }
                }
                Write-Host "NIVEA:$reason"
            }
            throw
        } finally { $stopSignal.Dispose() }
    } finally { if ($owned) { $gate.ReleaseMutex() }; $gate.Dispose() }
}

