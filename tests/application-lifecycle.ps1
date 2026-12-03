[CmdletBinding()]
param(
    [string]$Application = (Join-Path $PSScriptRoot '../build/Release/UnderTheRug.exe')
)

$ErrorActionPreference = 'Stop'
$binary = (Get-Item -LiteralPath $Application).FullName
$folder = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UnderTheRug'
if ((Test-Path -LiteralPath $folder) -or (Get-Process UnderTheRug -ErrorAction SilentlyContinue)) {
    throw 'Use a profile without file-based Road Rug settings and close Road Rug before running this test.'
}

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class RoadRugTestWindow {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string windowClass, string title);
    public static IntPtr Controller() { return FindWindow("UnderTheRug.Controller", null); }
    [DllImport("user32.dll")]
    public static extern int GetWindowThreadProcessId(IntPtr window, out int processId);
    [DllImport("user32.dll")]
    public static extern IntPtr GetDlgItem(IntPtr dialog, int control);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr window, int message, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")]
    private static extern IntPtr SendMessageTimeout(IntPtr window, int message, IntPtr wParam, IntPtr lParam,
        int flags, int timeout, out IntPtr result);
    public static int Combo(IntPtr dialog, int id, int message, int value) {
        var item = GetDlgItem(dialog, id);
        IntPtr result;
        if (item == IntPtr.Zero || SendMessageTimeout(item, message, (IntPtr)value, IntPtr.Zero,
            2, 1500, out result) == IntPtr.Zero) return -1;
        return result.ToInt32();
    }
}
'@

function Assert([bool]$Condition, [string]$Description) {
    if (-not $Condition) { throw $Description }
}

function Wait-For([scriptblock]$Check, [string]$Description) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $result = & $Check
        if ($result) { return $result }
        Start-Sleep -Milliseconds 75
    } while ($timer.ElapsedMilliseconds -lt 8000)
    throw $Description
}

function Run-Command([string]$Argument) {
    $command = Start-Process -FilePath $binary -ArgumentList $Argument -Wait -PassThru
    Assert ($command.ExitCode -eq 0) "Road Rug $Argument failed with exit code $($command.ExitCode)."
}

function Start-Quiet {
    $app = Start-Process -FilePath $binary -ArgumentList '--startup' -PassThru
    $controller = Wait-For {
        $window = [RoadRugTestWindow]::Controller()
        if ($window -ne [IntPtr]::Zero) { $window }
    } 'Road Rug did not create its controller.'
    $ownerId = 0
    $null = [RoadRugTestWindow]::GetWindowThreadProcessId($controller, [ref]$ownerId)
    Assert ($ownerId -eq $app.Id) 'Unexpected controller process.'
    Run-Command '--startup'
    Assert ([RoadRugTestWindow]::FindWindow('#32770', 'Road Rug Settings') -eq [IntPtr]::Zero) 'Startup opened settings.'
    Assert ([RoadRugTestWindow]::Controller() -eq $controller) 'Duplicate launch replaced the controller.'
    return $app
}

function Open-Settings([int]$ExpectedOwner) {
    Run-Command '--settings'
    $dialog = Wait-For {
        $window = [RoadRugTestWindow]::FindWindow('#32770', 'Road Rug Settings')
        if ($window -ne [IntPtr]::Zero) { $window }
    } 'The existing app did not open Settings.'
    $ownerId = 0
    $null = [RoadRugTestWindow]::GetWindowThreadProcessId($dialog, [ref]$ownerId)
    Assert ($ownerId -eq $ExpectedOwner) 'Settings opened in a duplicate instance.'
    return $dialog
}

try {
    $app = Start-Quiet
    $dialog = Open-Settings $app.Id
    $fabric = [RoadRugTestWindow]::Combo($dialog, 1308, 0x147, 0)
    $scale = [RoadRugTestWindow]::Combo($dialog, 1309, 0x147, 0)
    Assert ($fabric -ge 0 -and $scale -ge 0) 'Could not inspect the fabric settings.'
    $newFabric = ($fabric + 1) % 3
    $newScale = ($scale + 1) % 3
    Assert ([RoadRugTestWindow]::Combo($dialog, 1308, 0x14e, $newFabric) -eq $newFabric) 'Could not change the fabric.'
    Assert ([RoadRugTestWindow]::Combo($dialog, 1309, 0x14e, $newScale) -eq $newScale) 'Could not change the pattern scale.'
    Assert ([RoadRugTestWindow]::PostMessage($dialog, 0x111, [IntPtr]1, [IntPtr]::Zero)) 'Could not save Settings.'
    $null = Wait-For {
        [RoadRugTestWindow]::FindWindow('#32770', 'Road Rug Settings') -eq [IntPtr]::Zero
    } 'Settings did not close after saving.'
    Run-Command '--quit-installed'
    Assert ($app.WaitForExit(5000) -and (Test-Path -LiteralPath (Join-Path $folder 'state.dat'))) 'Shutdown did not persist settings.'
    $app = Start-Quiet
    $dialog = Open-Settings $app.Id
    Assert ([RoadRugTestWindow]::Combo($dialog, 1308, 0x147, 0) -eq $newFabric -and
        [RoadRugTestWindow]::Combo($dialog, 1309, 0x147, 0) -eq $newScale) 'Settings were not restored on relaunch.'
    Assert ([RoadRugTestWindow]::PostMessage($dialog, 0x111, [IntPtr]2, [IntPtr]::Zero)) 'Could not close Settings.'
    Run-Command '--quit-installed'
    Assert ($app.WaitForExit(5000)) 'Road Rug did not shut down.'
    Write-Output 'Quiet launch, single-instance activation, Settings edits, and restoration after relaunch passed.'
} finally {
    $stopped = Start-Process -FilePath $binary -ArgumentList '--quit-installed' -Wait -PassThru
    if ($stopped.ExitCode -eq 0 -and (Test-Path -LiteralPath $folder -PathType Container)) {
        foreach ($name in 'state.dat', 'state.backup', 'state.lock', 'Road Rug.log') {
            $fixture = Join-Path $folder $name
            if (Test-Path -LiteralPath $fixture -PathType Leaf) { Remove-Item -LiteralPath $fixture }
        }
        if (-not (Get-ChildItem -LiteralPath $folder -Force | Select-Object -First 1)) {
            [IO.Directory]::Delete($folder)
        }
    }
}
