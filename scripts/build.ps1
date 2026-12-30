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
	Write-Error "MariaDB Connector/C SDK not found at $MariaDBConnectorRoot. Install a MinGW-compatible SDK and pass its root with -MariaDBConnectorRoot."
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

$MariaDBLibDir = $null
$MariaDBImportLibrary = $null
foreach ($libCandidate in @(
	(Join-Path $MariaDBConnectorRoot "lib"),
	(Join-Path $MariaDBConnectorRoot "lib64"),
	(Join-Path $MariaDBConnectorRoot "lib\mariadb"),
	(Join-Path $MariaDBConnectorRoot "lib64\mariadb")
)) {
	if (-not (Test-Path $libCandidate)) { continue }
	foreach ($libraryName in @("libmariadb.dll.a", "libmariadb.a")) {
		$MariaDBImportLibrary = Get-ChildItem -Path $libCandidate -Filter $libraryName -File -ErrorAction SilentlyContinue | Select-Object -First 1
		if ($MariaDBImportLibrary) {
			$MariaDBLibDir = $libCandidate
			break
		}
	}
	if ($MariaDBImportLibrary) { break }
}

$MariaDBClientDll = Get-ChildItem -Path $MariaDBConnectorRoot -Filter "libmariadb.dll" -File -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $MariaDBClientDll) {
	Write-Error "libmariadb.dll was not found under $MariaDBConnectorRoot."
	exit 3
}

if (-not $MariaDBImportLibrary) {
	$MariaDBMsvcImportLibrary = Get-ChildItem -Path $MariaDBConnectorRoot -Filter "libmariadb.lib" -File -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
	if (-not $MariaDBMsvcImportLibrary) {
		Write-Error "No libmariadb.dll.a/libmariadb.a or MSVC libmariadb.lib was found under $MariaDBConnectorRoot."
		exit 3
	}

	$dlltool = Get-Command dlltool -ErrorAction SilentlyContinue
	$objdump = Get-Command objdump -ErrorAction SilentlyContinue
	if (-not $dlltool -or -not $objdump) {
		Write-Error "dlltool and objdump are required to create a MinGW import library from libmariadb.dll."
		exit 3
	}

	$exportTable = & $objdump.Source -p $MariaDBClientDll.FullName
	if ($LASTEXITCODE -ne 0) {
		Write-Error "Could not inspect exports from $($MariaDBClientDll.FullName)."
		exit 3
	}
	foreach ($symbol in @("mysql_init", "mysql_real_connect", "mysql_error", "mysql_close", "mysql_options")) {
		if (($exportTable -join "`n") -notlike "*$symbol*") {
			Write-Error "The MariaDB client DLL does not export required C API symbol $symbol."
			exit 3
		}
	}

	$generatedImportDir = Join-Path $BuildDir "mariadb-import"
	New-Item -ItemType Directory -Path $generatedImportDir -Force | Out-Null
	$definitionFile = Join-Path $generatedImportDir "libmariadb.def"
	$generatedImportLibrary = Join-Path $generatedImportDir "libmariadb.dll.a"
	@(
		"LIBRARY libmariadb.dll",
		"EXPORTS",
		"  mysql_init",
		"  mysql_real_connect",
		"  mysql_error",
		"  mysql_close",
		"  mysql_options"
	) | Set-Content -LiteralPath $definitionFile -Encoding ASCII

	& $dlltool.Source --input-def $definitionFile --dllname libmariadb.dll --output-lib $generatedImportLibrary -m i386:x86-64
	if ($LASTEXITCODE -ne 0) {
		Write-Error "Failed to create a MinGW import library from libmariadb.dll."
		exit 3
	}

	$MariaDBImportLibrary = Get-Item $generatedImportLibrary
	$MariaDBLibDir = $generatedImportDir
}

Write-Host "Using repo root:" $RepoRoot
Write-Host "Include dir:" $IncludeDir
Write-Host "MariaDB Connector/C include dir:" $MariaDBIncludeDir
Write-Host "MariaDB Connector/C library dir:" $MariaDBLibDir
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
	"-L$MariaDBLibDir",
	@($src),
	"-lglfw3",
	"-lopengl32",
	"-luser32",
	"-lgdi32",
	"-lkernel32",
	"-lshell32",
	"-lmariadb",
	"-o",
	$outExe
)

Write-Host "Using g++ at:" $gpp.Path
Write-Host "Building with args:" $compileArgs

& $gpp.Path @compileArgs
if ($LASTEXITCODE -ne 0) { Write-Error "g++ failed with exit code $LASTEXITCODE"; exit $LASTEXITCODE }
Write-Host "Built:" $outExe

$MariaDBRuntimeDir = Split-Path $MariaDBClientDll.FullName -Parent
$MariaDBRuntimeDlls = Get-ChildItem -Path $MariaDBRuntimeDir -Filter "*.dll" -File -ErrorAction SilentlyContinue
foreach ($runtimeDll in $MariaDBRuntimeDlls) {
	Copy-Item -Path $runtimeDll.FullName -Destination $BuildDir -Force
}

Write-Host "Running world node tests..."
& $outExe --run_tests
if ($LASTEXITCODE -ne 0) {
	Write-Error "Tests failed with exit code $LASTEXITCODE"
	exit $LASTEXITCODE
}
Write-Host "Tests passed."
exit 0

