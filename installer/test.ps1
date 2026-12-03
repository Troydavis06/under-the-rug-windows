[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$Setup,
    [string]$PreviousSetup,
    [switch]$ExerciseRunningUpgrade,
    [string]$LogDirectory = (Join-Path $PSScriptRoot '../build/installer-verification')
)

$ErrorActionPreference = 'Stop'
$appId = '{B7D5EE11-D677-4B8D-9215-D6EC4EEB3105}_is1'
$userUninstall = "HKCU:/Software/Microsoft/Windows/CurrentVersion/Uninstall/$appId"
$machineUninstall = "HKLM:/Software/Microsoft/Windows/CurrentVersion/Uninstall/$appId"
$local = [Environment]::GetFolderPath('LocalApplicationData')
$install = Join-Path $local 'Programs/UnderTheRug'
$config = Join-Path $local 'UnderTheRug'
$application = Join-Path $install 'UnderTheRug.exe'
$uninstaller = Join-Path $install 'unins000.exe'
$startMenu = Join-Path ([Environment]::GetFolderPath('Programs')) 'Road Rug/Road Rug.lnk'
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'Road Rug.lnk'
$startup = Join-Path ([Environment]::GetFolderPath('Startup')) 'Road Rug.lnk'
$newSetup = (Get-Item -LiteralPath $Setup).FullName
$oldSetup = if ($PreviousSetup) { (Get-Item -LiteralPath $PreviousSetup).FullName } else { $newSetup }
$logFolder = (New-Item -ItemType Directory -Path $LogDirectory -Force).FullName
$quiet = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
$shell = New-Object -ComObject WScript.Shell

function Assert([bool]$Condition, [string]$Description) {
    if (-not $Condition) { throw $Description }
}

function Run([string]$Executable, [string[]]$Arguments) {
    $result = Start-Process -FilePath $Executable -ArgumentList $Arguments -PassThru -Wait
    Assert ($result.ExitCode -eq 0) "$([IO.Path]::GetFileName($Executable)) $($Arguments[0]) returned $($result.ExitCode)."
}

function Assert-Link([string]$Path, [string]$Arguments) {
    Assert (Test-Path -LiteralPath $Path -PathType Leaf) 'Expected a Windows shortcut.'
    $shortcut = $shell.CreateShortcut($Path)
    Assert ($shortcut.TargetPath -ieq $application -and $shortcut.Arguments -eq $Arguments) 'Unexpected shortcut target or arguments.'
}

function State-Digests {
    foreach ($name in 'state.dat', 'state.backup') {
        $path = Join-Path $config $name
        if (Test-Path -LiteralPath $path -PathType Leaf) { (Get-FileHash -LiteralPath $path).Hash } else { 'absent' }
    }
}

foreach ($path in $userUninstall, $machineUninstall, $install, $startMenu, $desktop, $startup) {
    Assert (-not (Test-Path -LiteralPath $path)) 'Run installer verification in a profile without a Road Rug install or its shortcuts.'
}

$originalState = (State-Digests) -join ','
$configExisted = Test-Path -LiteralPath $config
if ($ExerciseRunningUpgrade) {
    Assert (-not $configExisted -and -not (Get-Process UnderTheRug -ErrorAction SilentlyContinue)) 'Run the live upgrade check without a running Road Rug or existing file-based configuration.'
}
$null = New-Item -ItemType Directory -Path $config -Force
$originalItems = (Get-Item -LiteralPath $config).Attributes
Assert (-not ($originalItems -band [IO.FileAttributes]::ReparsePoint)) 'Use an ordinary Road Rug configuration folder.'
$marker = Join-Path $config ('installer-verification-' + [guid]::NewGuid() + '.txt')
try {
    Set-Content -LiteralPath $marker -Value 'Installer preservation fixture'
    $markerDigest = (Get-FileHash -LiteralPath $marker).Hash
    Run $oldSetup ($quiet + '/TASKS=startup,desktopicon' + "/LOG=`"$logFolder\install.log`"")
    Assert ((Test-Path -LiteralPath $userUninstall) -and -not (Test-Path -LiteralPath $machineUninstall)) 'Expected a per-user entry in Installed Apps.'
    $registered = Get-ItemProperty -LiteralPath $userUninstall
    Assert ($registered.DisplayName -eq 'Road Rug' -and $registered.Publisher -eq 'Under the Rug Windows contributors') 'Installer metadata mismatch.'
    Assert-Link $startMenu '--settings'
    Assert-Link $desktop ''
    Assert-Link $startup '--startup'
    Run $application @('--shell-smoke-test')
    Run $application @('--startup-state')
    Run $application @('--disable-startup')
    Assert (-not (Test-Path -LiteralPath $startup)) 'App could not disable startup.'
    if ($ExerciseRunningUpgrade) {
        $running = Start-Process -FilePath $application -ArgumentList '--startup' -PassThru
        $timer = [Diagnostics.Stopwatch]::StartNew()
        while (-not (Test-Path -LiteralPath (Join-Path $config 'state.dat')) -and $timer.ElapsedMilliseconds -lt 8000) {
            Start-Sleep -Milliseconds 100
        }
        Assert ((Test-Path -LiteralPath (Join-Path $config 'state.dat')) -and -not $running.HasExited) 'Installed app could not create configuration before upgrade.'
        $originalState = (State-Digests) -join ','
    }
    Run $newSetup ($quiet + "/LOG=`"$logFolder\upgrade.log`"")
    if ($ExerciseRunningUpgrade) { Assert ($running.WaitForExit(5000)) 'Upgrade did not close the running app.' }
    $registered = Get-ItemProperty -LiteralPath $userUninstall
    $upgradedVersion = (Get-Item -LiteralPath $newSetup).VersionInfo.ProductVersion
    Assert (([version]$registered.DisplayVersion).ToString(3) -eq ([version]$upgradedVersion).ToString(3)) 'Upgrade metadata mismatch.'
    Assert (-not (Test-Path -LiteralPath $startup)) 'Silent upgrade changed the current startup preference.'
    Assert-Link $startMenu '--settings'
    Assert-Link $desktop ''
    Assert (((State-Digests) -join ',') -eq $originalState -and (Get-FileHash -LiteralPath $marker).Hash -eq $markerDigest) 'Upgrade changed user configuration.'
    Run $application @('--enable-startup')
    Assert-Link $startup '--startup'
    if ($ExerciseRunningUpgrade) {
        $running = Start-Process -FilePath $application -ArgumentList '--startup' -PassThru
        Start-Sleep -Milliseconds 700
        Assert (-not $running.HasExited) 'Upgraded application did not stay open.'
    }
    Run $uninstaller ($quiet + "/LOG=`"$logFolder\uninstall.log`"")
    if ($ExerciseRunningUpgrade) { Assert ($running.WaitForExit(5000)) 'Uninstaller did not close the running app.' }
    foreach ($path in $userUninstall, $application, $uninstaller, $startMenu, $desktop, $startup) {
        Assert (-not (Test-Path -LiteralPath $path)) 'Uninstall left installed files, registration, or shortcuts.'
    }
    Assert (((State-Digests) -join ',') -eq $originalState -and (Get-FileHash -LiteralPath $marker).Hash -eq $markerDigest) 'Default uninstall changed user configuration.'
    Write-Output 'Install, per-user registration, shortcuts, installed live Shell smoke, upgrade, startup preference, and clean uninstall passed.'
} finally {
    if (Test-Path -LiteralPath $uninstaller) {
        Run $uninstaller ($quiet + "/LOG=`"$logFolder\cleanup.log`"")
    }
    if (Test-Path -LiteralPath $marker) { Remove-Item -LiteralPath $marker }
    if ($ExerciseRunningUpgrade -and -not (Test-Path -LiteralPath $application)) {
        foreach ($name in 'state.dat', 'state.backup', 'state.lock', 'Road Rug.log') {
            $path = Join-Path $config $name
            if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
        }
    }
    if (-not $configExisted -and -not (Get-ChildItem -LiteralPath $config -Force | Select-Object -First 1)) {
        [IO.Directory]::Delete($config)
    }
}
