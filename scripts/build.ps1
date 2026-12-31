param(
	[string]$MariaDBConnectorRoot = ""
)

[string]$OutName = $null

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$CppDir = Join-Path $RepoRoot "cpp"
$IncludeDir = Join-Path $CppDir "include"
$ImguiDir = Join-Path $CppDir "include/imgui"
$Lib64Dir = Join-Path $CppDir "lib64"
$LibDir = Join-Path $CppDir "lib"
$BuildDir = Join-Path $RepoRoot "build"
New-Item -ItemType Directory -Path $BuildDir -Force | Out-Null

if (-not $MariaDBConnectorRoot) {
	$MariaDBConnectorRoot = Join-Path $RepoRoot "thirdparty\MariaDB Connector C 64-bit"
}

if (-not (Test-Path $MariaDBConnectorRoot)) {
	Write-Error "MariaDB Connector/C headers not found at $MariaDBConnectorRoot. Pass the header root with -MariaDBConnectorRoot; the runtime DLL is optional."
	exit 3
}

$MariaDBIncludeDir = $null
foreach ($includeCandidate in @(
	(Join-Path $MariaDBConnectorRoot "include"),
	(Join-Path $MariaDBConnectorRoot "include\mariadb")
)) {
	if (Test-Path (Join-Path $includeCandidate "mysql.h")) {
		$MariaDBIncludeDir = $includeCandidate
		break
	}
}
if (-not $MariaDBIncludeDir) {
	Write-Error "mysql.h was not found under $MariaDBConnectorRoot. XAMPP's server directory does not include Connector/C development headers."
	exit 3
}

$MariaDBClientDll = Get-ChildItem -Path $MariaDBConnectorRoot -Filter "libmariadb.dll" -File -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
Write-Host "Using repo root:" $RepoRoot
Write-Host "Include dir:" $IncludeDir
Write-Host "MariaDB Connector/C include dir:" $MariaDBIncludeDir
Write-Host "MySQL lib64 dir:" $Lib64Dir
Write-Host "Lib dir:" $LibDir
Write-Host "Build dir:" $BuildDir

# Gather source files: top-level main and any sources under cpp/src
$src = @()
$main = Join-Path $CppDir "main.cpp"
if (Test-Path $main) { $src += $main }
$src += Get-ChildItem -Path (Join-Path $CppDir "src") -Include *.c,*.cpp -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
$src += Get-ChildItem -Path ($ImguiDir) -Include *.c,*.cpp -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
$src = $src | Select-Object -Unique

if ($src.Count -eq 0) {
	Write-Error "No source files found in $CppDir (expected main.cpp and cpp/src/*)."
	exit 1
}

# Detect available compiler
$gpp = Get-Command g++ -ErrorAction SilentlyContinue

if (-not $gpp) {
	Write-Error "g++ not found on PATH. Please install MinGW/MSYS2 or add g++ to PATH, or run the provided setup script."
	exit 2
}

$OutName = Read-Host -Prompt "bin name"
if ([string]::IsNullOrWhiteSpace($OutName)) { $OutName = "test" }

$releaseResponse = Read-Host -Prompt "Release build? (y/N)"
$buildConfigArgs = @("-g")
if ($releaseResponse -match "^(y|yes)$") {
	$buildConfigArgs = @("-O2", "-DNDEBUG", "-g0")
	Write-Host "Building release configuration."
} else {
	Write-Host "Building debug configuration."
}

$outExe = Join-Path $BuildDir ($OutName + ".exe")

# Minimal g++ build: hardcoded libraries (-lglfw3 -lopengl32)
$compileArgs = @("-std=c++17") + $buildConfigArgs + @(
	"-I$IncludeDir",
	"-I$MariaDBIncludeDir",
	"-L$Lib64Dir",
	"-L$LibDir",
	@($src),
	"-lglfw3",
	"-lopengl32",
	"-luser32",
	"-lgdi32",
	"-lkernel32",
	"-lshell32",
	"-o",
	$outExe
)

Write-Host "Using g++ at:" $gpp.Path
Write-Host "Building with args:" $compileArgs

& $gpp.Path @compileArgs
if ($LASTEXITCODE -ne 0) { Write-Error "g++ failed with exit code $LASTEXITCODE"; exit $LASTEXITCODE }
Write-Host "Built:" $outExe

if ($MariaDBClientDll) {
	$MariaDBRuntimeDir = Split-Path $MariaDBClientDll.FullName -Parent
	$MariaDBRuntimeDlls = Get-ChildItem -Path $MariaDBRuntimeDir -Filter "*.dll" -File -ErrorAction SilentlyContinue
	foreach ($runtimeDll in $MariaDBRuntimeDlls) {
		Copy-Item -Path $runtimeDll.FullName -Destination $BuildDir -Force
	}
} else {
	Write-Host "MariaDB client DLL not found; database initialization will be skipped at runtime."
}

Write-Host "Running world node tests..."
& $outExe --run_tests
if ($LASTEXITCODE -ne 0) {
	Write-Error "Tests failed with exit code $LASTEXITCODE"
	exit $LASTEXITCODE
}
Write-Host "Tests passed."
exit 0

