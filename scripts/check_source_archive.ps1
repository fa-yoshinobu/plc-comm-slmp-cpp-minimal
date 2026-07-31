[CmdletBinding()]
param(
    [string]$Treeish = "HEAD",
    [switch]$Worktree,
    [switch]$UseWorktreeAttributes,
    [switch]$SkipValidation
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repositoryRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$workRoot = Join-Path $repositoryRoot ("build/source-archive-check-" + [guid]::NewGuid().ToString("N"))
$archivePath = Join-Path $workRoot "source.zip"
$extractRoot = Join-Path $workRoot "extracted"

try {
    [void](New-Item -ItemType Directory -Path $workRoot -Force)
    $archiveTreeish = $Treeish
    if ($Worktree) {
        $temporaryIndex = Join-Path $workRoot "worktree.index"
        $previousIndex = $env:GIT_INDEX_FILE
        try {
            $env:GIT_INDEX_FILE = $temporaryIndex
            & git -C $repositoryRoot read-tree HEAD
            if ($LASTEXITCODE -ne 0) { throw "Cannot initialize the temporary worktree index." }
            & git -C $repositoryRoot add -A -- .
            if ($LASTEXITCODE -ne 0) { throw "Cannot stage the worktree in the temporary index." }
            $archiveTreeish = (& git -C $repositoryRoot write-tree).Trim()
            if ($LASTEXITCODE -ne 0 -or -not $archiveTreeish) {
                throw "Cannot write the temporary worktree tree."
            }
        }
        finally {
            $env:GIT_INDEX_FILE = $previousIndex
        }
    }
    else {
        & git -C $repositoryRoot rev-parse --verify "$Treeish`^{tree}" *> $null
        if ($LASTEXITCODE -ne 0) { throw "Cannot resolve treeish '$Treeish'." }
    }

    $archiveArguments = @("archive", "--format=zip", "--output=$archivePath")
    if ($UseWorktreeAttributes -or $Worktree) { $archiveArguments += "--worktree-attributes" }
    $archiveArguments += $archiveTreeish
    & git -C $repositoryRoot @archiveArguments
    if ($LASTEXITCODE -ne 0) { throw "git archive failed for '$archiveTreeish'." }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($archivePath)
    try {
        $archiveFiles = @($archive.Entries |
            Where-Object { -not $_.FullName.EndsWith("/") } |
            ForEach-Object { $_.FullName.Replace("\", "/") } |
            Sort-Object -Unique)
    }
    finally {
        $archive.Dispose()
    }

    $trackedFiles = @(& git -C $repositoryRoot ls-tree -r --name-only $archiveTreeish |
        ForEach-Object { $_.Replace("\", "/") } |
        Sort-Object -Unique)
    if ($LASTEXITCODE -ne 0) { throw "Cannot enumerate tracked files for '$Treeish'." }

    $requiredRootFiles = @("CHANGELOG.md", "LICENSE", "README.md", "run_ci.bat")
    $missingRootFiles = @($requiredRootFiles | Where-Object { $_ -notin $archiveFiles })
    if ($missingRootFiles.Count -ne 0) {
        throw "Source archive is missing required root files: $($missingRootFiles -join ', ')"
    }

    $manifestCandidates = @("package.json", "pyproject.toml", "Cargo.toml", "library.json", "library.properties", "CMakeLists.txt") +
        @($trackedFiles | Where-Object { $_ -match '\.(sln|csproj)$' })
    if (@($manifestCandidates | Where-Object { $_ -in $archiveFiles }).Count -eq 0) {
        throw "Source archive contains no recognized build manifest."
    }

    $guideRoots = @("docsrc/user", "docs")
    foreach ($guide in @("GETTING_STARTED.md", "USAGE_GUIDE.md", "PROFILES.md", "GOTCHAS.md", "API_REFERENCE.md")) {
        if (@($guideRoots | ForEach-Object { "$_/$guide" } | Where-Object { $_ -in $archiveFiles }).Count -eq 0) {
            throw "Source archive is missing standard user guide '$guide'."
        }
    }

    $requiredTracked = @($trackedFiles | Where-Object {
        $_ -match '^(test|tests|\.github|docsrc/maintainer|internal_docs|scripts|tools)/' -or
        $_ -in @("AGENTS.md", "TODO.md", "release_check.bat", "run_ci.bat")
    })
    $missingTracked = @($requiredTracked | Where-Object { $_ -notin $archiveFiles })
    if ($missingTracked.Count -ne 0) {
        throw "Source archive omits tracked validation or maintainer material: $($missingTracked -join ', ')"
    }
    if (@($archiveFiles | Where-Object { $_ -match '^(test|tests)/' }).Count -eq 0) {
        throw "Source archive contains no repository tests."
    }

    $forbidden = @($archiveFiles | Where-Object {
        $_ -match '^(build|build_win|release-artifacts)/'
    })
    if ($forbidden.Count -ne 0) {
        throw "Source archive contains generated or release-output files: $($forbidden -join ', ')"
    }

    if (-not $SkipValidation) {
        Expand-Archive -LiteralPath $archivePath -DestinationPath $extractRoot
        $validationTemp = Join-Path $extractRoot "build/source-archive-validation"
        [void](New-Item -ItemType Directory -Path $validationTemp -Force)
        $previousTemp = $env:TEMP
        $previousTmp = $env:TMP
        $env:TEMP = $validationTemp
        $env:TMP = $validationTemp
        Push-Location $extractRoot
        try {
            if ($env:OS -eq "Windows_NT") {
                & cmd.exe /d /c run_ci.bat
                if ($LASTEXITCODE -ne 0) { throw "run_ci.bat failed from the extracted source archive." }
            }
            else {
                $testExecutable = Join-Path $validationTemp "slmp_minimal_tests"
                & g++ -std=c++17 -pedantic-errors -Wall -Wextra -Isrc tests/slmp_minimal_tests.cpp src/slmp_minimal.cpp src/slmp_error_codes.cpp src/slmp_high_level.cpp -o $testExecutable
                if ($LASTEXITCODE -ne 0) { throw "Host test build failed from the extracted source archive." }
                & $testExecutable
                if ($LASTEXITCODE -ne 0) { throw "Host tests failed from the extracted source archive." }
                & python tests/test_generate_api_reference.py
                if ($LASTEXITCODE -ne 0) { throw "API reference generator tests failed from the extracted source archive." }
                & python scripts/generate_api_reference.py --title "SLMP C++ API Reference" --output docsrc/user/API_REFERENCE.md --input src/slmp_minimal.h --input src/slmp_high_level.h --input src/slmp_arduino_transport.h --input src/slmp_error_codes.h --input src/slmp_utility.h --predefine SLMP_MINIMAL_ENABLE_HIGH_LEVEL=1 --predefine SLMP_ENABLE_UDP_TRANSPORT=1 --check
                if ($LASTEXITCODE -ne 0) { throw "API reference check failed from the extracted source archive." }
                & python scripts/run_socket_integration.py --compiler g++
                if ($LASTEXITCODE -ne 0) { throw "Socket integration failed from the extracted source archive." }
            }
        }
        finally {
            Pop-Location
            $env:TEMP = $previousTemp
            $env:TMP = $previousTmp
        }
    }

    $sourceLabel = if ($Worktree) { "worktree" } else { $Treeish }
    Write-Host "[OK] Source archive contract passed: source=$sourceLabel files=$($archiveFiles.Count) validation=$(-not $SkipValidation)"
}
finally {
    if (Test-Path -LiteralPath $workRoot) {
        Remove-Item -LiteralPath $workRoot -Recurse -Force
    }
}
