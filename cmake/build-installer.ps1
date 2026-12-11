$ErrorActionPreference = 'Stop'

function Find-InnoSetupCompiler {
    if ($env:INNO_SETUP_ISCC) {
        if (-not (Test-Path -LiteralPath $env:INNO_SETUP_ISCC -PathType Leaf)) {
            throw 'INNO_SETUP_ISCC must point to an existing ISCC.exe file.'
        }
        return (Get-Item -LiteralPath $env:INNO_SETUP_ISCC).FullName
    }

    $command = Get-Command ISCC.exe -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($command) {
        return $command.Source
    }

    $installRoots = @(${env:ProgramFiles(x86)}, $env:ProgramFiles, "$env:LOCALAPPDATA\Programs")
    foreach ($root in $installRoots) {
        if ($root) {
            $candidate = Join-Path $root 'Inno Setup 6\ISCC.exe'
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                return $candidate
            }
        }
    }
    throw 'Inno Setup 6 compiler not found. Install Inno Setup or set INNO_SETUP_ISCC to ISCC.exe.'
}

$workspace = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $workspace 'build'
$releaseExe = Join-Path $buildDir 'Release\steam-tunnel.exe'
$outputDir = Join-Path $workspace 'out\installer'
$stage = $null
$publication = $null

try {
    if (-not (Test-Path -LiteralPath $releaseExe -PathType Leaf) -or
        -not (Test-Path -LiteralPath (Join-Path $buildDir 'cmake_install.cmake') -PathType Leaf)) {
        throw 'Release build not found. Run build.bat before build-installer.bat.'
    }

    $compiler = Find-InnoSetupCompiler
    $stageRoot = (Get-Item -LiteralPath $buildDir).FullName
    $stage = Join-Path $stageRoot ('installer-stage-' + [guid]::NewGuid().ToString('N'))
    $packageDir = Join-Path $stage 'package'
    $installerDir = Join-Path $stage 'output'
    [IO.Directory]::CreateDirectory($stage) | Out-Null

    & cmake.exe --install $buildDir --config Release --prefix $packageDir
    if ($LASTEXITCODE -ne 0) {
        throw "CMake could not prepare the Release package (exit $LASTEXITCODE)."
    }

    $application = Join-Path $packageDir 'steam-tunnel.exe'
    $versionOutput = (& $application version | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $versionOutput -cnotmatch '^Steam P2P Tunnel ([0-9]+\.[0-9]+\.[0-9]+)$') {
        throw 'Could not read the version from the packaged steam-tunnel.exe.'
    }
    $version = $Matches[1]
    $script = Join-Path $workspace 'InnoSetupScript.iss'
    & $compiler "/DAppVersion=$version" "/DPackageDir=$packageDir" "/DInstallerDir=$installerDir" $script
    if ($LASTEXITCODE -ne 0) {
        throw "Inno Setup could not compile the installer (exit $LASTEXITCODE)."
    }

    $filename = "Steam-P2P-Tunnel-$version-windows-x64-setup.exe"
    $compiledInstaller = Get-Item -LiteralPath (Join-Path $installerDir $filename)
    if ($compiledInstaller.Length -eq 0) {
        throw 'Inno Setup produced an empty installer.'
    }

    [IO.Directory]::CreateDirectory($outputDir) | Out-Null
    $destination = Join-Path $outputDir $filename
    $publication = Join-Path $outputDir ('.installer-' + [guid]::NewGuid().ToString('N') + '.tmp')
    [IO.File]::Copy($compiledInstaller.FullName, $publication)
    if ([IO.File]::Exists($destination)) {
        [IO.File]::Replace($publication, $destination, [NullString]::Value)
    } else {
        [IO.File]::Move($publication, $destination)
    }
    Write-Host "Installer ready: $destination"
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
} finally {
    if ($publication -and [IO.File]::Exists($publication)) {
        Remove-Item -LiteralPath $publication -ErrorAction SilentlyContinue
    }
    if ($stage -and (Test-Path -LiteralPath $stage -PathType Container)) {
        $stageDirectory = Get-Item -LiteralPath $stage
        if ($stageDirectory.Parent.FullName -eq $stageRoot -and
            $stageDirectory.Name -match '^installer-stage-[0-9a-f]{32}$' -and
            -not ($stageDirectory.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Remove-Item -LiteralPath $stageDirectory.FullName -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}
