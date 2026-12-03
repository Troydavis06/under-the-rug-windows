[CmdletBinding()]
param(
    [string]$Compiler = 'ISCC.exe',
    [string]$Application = (Join-Path $PSScriptRoot '../build/Release/UnderTheRug.exe'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '../dist')
)

$ErrorActionPreference = 'Stop'
$compilerPath = (Get-Command -Name $Compiler -CommandType Application -ErrorAction Stop).Source
$binary = Get-Item -LiteralPath $Application
$version = $binary.VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') {
    throw 'Build the x64 Release application before packaging.'
}
$compilerVersion = & $compilerPath --version
if ($LASTEXITCODE -ne 0 -or $compilerVersion -notmatch '^\d+\.\d+\.\d+$' -or [version]$compilerVersion -lt [version]'7.0.0') {
    throw 'Road Rug requires Inno Setup 7 or newer.'
}
$output = (New-Item -ItemType Directory -Path $OutputDirectory -Force).FullName
$script = Join-Path $PSScriptRoot 'RoadRug.iss'
& $compilerPath --no-ide-signtools "--define=PackageVersion=$version" "--define=BinaryPath=$($binary.FullName)" "--output-dir=$output" $script
if ($LASTEXITCODE -ne 0) {
    throw "Inno Setup compilation failed with exit code $LASTEXITCODE."
}
$package = Join-Path $output "RoadRug-Setup-$version-x64.exe"
$digest = Get-FileHash -LiteralPath $package -Algorithm SHA256
"$($digest.Hash.ToLowerInvariant())  $(Split-Path -Leaf $package)" |
    Set-Content -LiteralPath "$package.sha256" -Encoding ASCII
Get-Item -LiteralPath $package, "$package.sha256"
