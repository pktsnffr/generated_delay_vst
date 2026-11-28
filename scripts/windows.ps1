# Configure, build, test, export, and install from VS Code or an ordinary terminal.
[CmdletBinding()]
param(
    [ValidateSet('Configure', 'Build', 'Test', 'Package', 'Install')]
    [string]$Action = 'Build',
    [string]$Destination,
    [ValidateRange(1, 128)]
    [int]$Parallel = [Math]::Max(1, [Math]::Min(4, [Environment]::ProcessorCount))
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Preserve external command failures so VS Code and CI cannot report false success.
function Invoke-Native {
    param([string]$CommandPath, [string[]]$Arguments)
    Write-Host "> $CommandPath $($Arguments -join ' ')"
    & $CommandPath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code ${LASTEXITCODE}: $CommandPath"
    }
}

function Find-Tool {
    param([string]$Name)
    $tool = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -eq $tool) {
        throw "$Name was not found on PATH. Install the documented development tools and reopen VS Code."
    }
    return $tool.Source
}

# Load Microsoft's x64 compiler and Windows SDK without requiring a developer prompt or IDE.
function Initialize-X64BuildTools {
    $compiler = Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue
    if (($env:VSCMD_ARG_TGT_ARCH -in @('x64', 'amd64')) -and ($null -ne $compiler)) {
        return
    }

    $vswhere = Get-Command vswhere.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($null -ne $vswhere) {
        $vswherePath = $vswhere.Source
    } else {
        $vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    }
    if (-not (Test-Path -LiteralPath $vswherePath -PathType Leaf)) {
        throw 'Microsoft C++ Build Tools were not found. Install the C++ workload and Windows SDK described in README.md.'
    }

    $installation = & $vswherePath -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (($LASTEXITCODE -ne 0) -or [string]::IsNullOrWhiteSpace(($installation -join ''))) {
        throw 'No MSVC x64 toolchain was found. Add the C++ x64/x86 compiler and a Windows SDK to Build Tools.'
    }
    $installation = [string]($installation | Select-Object -First 1)
    $devShell = Join-Path $installation 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
    if (-not (Test-Path -LiteralPath $devShell -PathType Leaf)) {
        throw "The Build Tools developer shell is missing: $devShell. Repair the Build Tools installation."
    }
    Import-Module $devShell
    Enter-VsDevShell -VsInstallPath $installation -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'

    if (($env:VSCMD_ARG_TGT_ARCH -notin @('x64', 'amd64')) -or
        ($null -eq (Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue))) {
        throw 'Build Tools did not initialize an x64 MSVC compiler environment.'
    }
}

# Use the checkout containing this script, regardless of the terminal's current directory.
$repository = Split-Path -Parent $PSScriptRoot
Push-Location $repository
try {
    if ($env:OS -ne 'Windows_NT' -or -not [Environment]::Is64BitOperatingSystem) {
        throw 'The VST3 workflow requires 64-bit Windows. Use the dsp-release preset for portable DSP tests.'
    }
    Initialize-X64BuildTools
    $cmake = Find-Tool 'cmake.exe'
    $ctest = Find-Tool 'ctest.exe'
    $null = Find-Tool 'ninja.exe'
    $env:CMAKE_BUILD_PARALLEL_LEVEL = [string]$Parallel

    # All actions refresh configuration; subsequent builds reuse valid outputs.
    Invoke-Native $cmake @('--preset', 'windows-release')
    if ($Action -eq 'Configure') { return }
    Invoke-Native $cmake @('--build', '--preset', 'windows-release', '--parallel', [string]$Parallel)
    if ($Action -eq 'Build') { return }

    # Test the DSP and real VST3 bundle before packaging or copying an installation.
    Invoke-Native $ctest @('--preset', 'windows-release')
    if ($Action -eq 'Test') { return }

    $bundle = Join-Path $repository 'build\windows-release\GeneratedDelay_artefacts\Release\VST3\Generated Delay.vst3'
    $binary = Join-Path $bundle 'Contents\x86_64-win\Generated Delay.vst3'
    if (-not (Test-Path -LiteralPath $binary -PathType Leaf)) {
        throw "The complete Windows x64 VST3 bundle was not produced: $binary"
    }

    # Include the directory root and hidden metadata; Compress-Archive omits hidden files.
    if ($Action -eq 'Package') {
        $distribution = Join-Path $repository 'dist'
        $null = New-Item -ItemType Directory -Path $distribution -Force
        $archive = Join-Path $distribution 'Generated-Delay-Windows-x64.zip'
        $temporaryArchive = Join-Path $distribution ([Guid]::NewGuid().ToString() + '.zip')
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        try {
            [IO.Compression.ZipFile]::CreateFromDirectory($bundle, $temporaryArchive,
                [IO.Compression.CompressionLevel]::Optimal, $true)
            Move-Item -LiteralPath $temporaryArchive -Destination $archive -Force
        } finally {
            if (Test-Path -LiteralPath $temporaryArchive) {
                Remove-Item -LiteralPath $temporaryArchive -Force
            }
        }
        Write-Host "Exported $archive"
        return
    }

    # Copy only this plug-in's bundle; do not remove unrelated files in a custom VST3 folder.
    if ([string]::IsNullOrWhiteSpace($Destination)) {
        if ([string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
            throw 'LOCALAPPDATA is unset. Supply -Destination with a writable custom VST3 parent folder.'
        }
        $Destination = Join-Path $env:LOCALAPPDATA 'Programs\Common\VST3'
    }
    $Destination = [IO.Path]::GetFullPath($Destination)
    $installedBundle = Join-Path $Destination 'Generated Delay.vst3'
    if ($installedBundle.StartsWith($bundle, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'The installation destination must be outside the build bundle.'
    }
    $null = New-Item -ItemType Directory -Path $Destination -Force
    Copy-Item -LiteralPath $bundle -Destination $Destination -Recurse -Force
    Write-Host "Installed $installedBundle"
    Write-Host "In Live, enable the VST3 custom folder and select: $Destination"
} finally {
    Pop-Location
}
