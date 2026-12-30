# Diagnostic and opt-in interactive client for Metroid Usb7 and Windows usbser.sys
[CmdletBinding(DefaultParameterSetName='Read')]
param([ValidateRange(0,60)][int]$WaitSeconds=15,[Parameter(ParameterSetName='Read')][switch]$ListOnly,
      [Parameter(ParameterSetName='Interactive')][switch]$Shell,
      [Parameter(ParameterSetName='Test')][Alias('TestShell')][switch]$ShellTest)
$ErrorActionPreference='Stop'
function Find-MetroidGadget {
    Get-CimInstance -ClassName Win32_PnPEntity -Filter "PNPClass='Ports'" -Property Name,PNPDeviceID,Present |
        Where-Object { $_.Present -and $_.PNPDeviceID -match '^USB\\VID_0525&PID_A4A7[\\&]' -and $_.Name -match '\(COM[0-9]+\)' }
}
$timer=[Diagnostics.Stopwatch]::StartNew()
do {
    $found=@(Find-MetroidGadget)
    if ($ListOnly) { Write-Output "Matching Linux CDC ACM ports: $($found.Count)"; return }
    if ($found.Count) { break }
    Start-Sleep -Milliseconds 450
} while ($timer.Elapsed.TotalSeconds -lt $WaitSeconds)
if ($found.Count -ne 1) { throw "Expected one Linux CDC ACM port, found $($found.Count)" }
$name=[regex]::Match($found[0].Name,'\(COM[0-9]+\)').Value.Trim('(',')')
Write-Output "Linux CDC ACM $name"
$port=[IO.Ports.SerialPort]::new($name,9600,[IO.Ports.Parity]::None,8,[IO.Ports.StopBits]::One)
try {
    $port.ReadTimeout=3500
    $port.WriteTimeout=1500
    $port.DtrEnable=$true
    $port.Open()
    Start-Sleep -Milliseconds 800
    foreach ($request in 'ping','status','temp','touch','memory','dmesg') {
        $port.WriteLine($request)
        $response=$port.ReadTo("END Usb7" + [char]13 + [char]10)
        if ($request -eq 'ping' -and $response.Trim() -ne 'PONG Metroid Usb7') {throw 'Wrong handshake'}
        if ($request -eq 'status' -and $response -notmatch 'USB configured') {throw 'UDC state not confirmed'}
        if ($request -eq 'touch' -and $response -notmatch 'FW_INIT') {throw 'Touch diagnostics missing'}
        if ($request -eq 'dmesg' -and $response -notmatch 'Linux version 7\.4\.0-metroid-usb7') {throw 'Kernel banner missing'}
        if ($request -eq 'temp' -and $response -notmatch 'TSENS1 CPU max \d+ mC  mask 3') {Write-Warning 'CPU sensors incomplete. Reboot promptly.'}
        if ($request -eq 'memory' -and $response -notmatch 'EFI descriptors [1-9]') {Write-Warning 'No EFI map'}
        Write-Output $response
    }
    Write-Output 'PASS Metroid Usb7 CDC ACM'
    if ($Shell -or $ShellTest) {
        if ($Shell -and [Console]::IsInputRedirected) {throw 'Interactive mode needs a terminal'}
        $end="END Usb7" + [char]13 + [char]10
        $port.WriteLine('shell')
        $question=$port.ReadTo($end)
        if ($question -notmatch 'Hold bottom center') {throw "Session request failed. $question"}
        Write-Host 'Lift all fingers, then hold one at bottom center for 1 s. Reboot within 20 s of PID 1.'
        $port.ReadTimeout=13000
        $banner=$port.ReadTo('mobile@kotost$ ')
        Write-Host $banner
        $port.ReadTimeout=3500
        if ($ShellTest) {
            $port.Write("id`nuname -r`ncat /etc/os-release`necho KotostRAM > /tmp/test-usb7`ncat /tmp/test-usb7`nexit`n")
            $reply=$port.ReadTo($end).Replace("`r","")
            Write-Output $reply
            if ($reply -notmatch 'uid=1000\(mobile\)' -or $reply -notmatch 'gid=1000' -or
                $reply -notmatch '(?m)^ID=alpine$' -or $reply -notmatch '(?m)^VERSION_ID=3\.25\.1$' -or $reply -notmatch '(?m)^KotostRAM$' -or
                $reply -notmatch '(?m)^7\.4\.0-metroid-usb7$' -or $reply -notmatch 'Session closed') {
                throw 'Unexpected shell transcript'
            }
        } else {
            $prior=[Console]::TreatControlCAsInput
            $window=''
            $clock=[Diagnostics.Stopwatch]::StartNew()
            try {
                [Console]::TreatControlCAsInput=$true
                [Console]::Write('mobile@kotost$ ')
                while ($clock.Elapsed.TotalSeconds -lt 16) {
                    $text=$port.ReadExisting()
                    if ($text.Length) {
                        [Console]::Write($text)
                        $window+=$text
                        if ($window.EndsWith($end)) {break}
                        if ($window.Length -gt 80) {$window=$window.Substring($window.Length-80)}
                    }
                    if ([Console]::KeyAvailable) {
                        $key=[Console]::ReadKey($true)
                        $value=switch ($key.Key.ToString()) {
                            'Backspace' { [string][char]127 }
                            'UpArrow'   { [string][char]27+'[A' }
                            'DownArrow' { [string][char]27+'[B' }
                            'RightArrow'{ [string][char]27+'[C' }
                            'LeftArrow' { [string][char]27+'[D' }
                            default { if ([int]$key.KeyChar) {[string]$key.KeyChar} }
                        }
                        if ($value) {$port.Write([string]$value)}
                    } else {Start-Sleep -Milliseconds 12}
                }
                if (!$window.EndsWith($end)) {
                    $port.Write([string][char]3+"exit`n")
                    throw 'Time limit. Reboot with three Volume Down clicks now.'
                }
            } finally {[Console]::TreatControlCAsInput=$prior}
        }
        $port.WriteLine('ping')
        if ($port.ReadTo($end).Trim() -ne 'PONG Metroid Usb7') {throw 'Diagnostic mode did not return'}

        Write-Output 'PASS Alpine mobile session and diagnostic reconnect.'
    }
    else {
        Write-Host 'Touch with two fingers, then lift both.'
        Start-Sleep -Milliseconds 2500
    }
    $port.WriteLine('temp')
    Write-Output ($port.ReadTo("END Usb7" + [char]13 + [char]10))
    $port.WriteLine('touch')
    $late=$port.ReadTo("END Usb7" + [char]13 + [char]10)
    Write-Output $late
    if ($late -match 'CONTACT_FRAMES [1-9][0-9]* ') {Write-Output 'PASS contact captured'}
    else {Write-Warning 'No contact confirmed. Check VALID, INIT_RUN and FW_INIT.'}
} finally {
    $port.Dispose()
}
