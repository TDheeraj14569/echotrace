# EchoTrace Windows PowerShell CMake wrapper
# Usage: .\build.ps1 [cli|debug|tests|bench|clean]

param(
    [string]$Target = "cli"
)

$ErrorActionPreference = "Stop"

# Ensure MSYS2 MinGW64 CMake/Ninja/GCC are discoverable when not on user PATH
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    foreach ($dir in @("C:\msys64\mingw64\bin", "C:\msys64\usr\bin", "C:\Program Files\CMake\bin")) {
        if (Test-Path $dir) { $env:PATH = "$dir;$env:PATH" }
    }
}

$genArgs = @()
if (Get-Command ninja -ErrorAction SilentlyContinue) {
    $genArgs = @("-G", "Ninja")
}

function Invoke-Configure($buildDir, $buildType) {
    cmake -S . -B $buildDir @genArgs "-DCMAKE_BUILD_TYPE=$buildType" "-DECHOTRACE_BUILD_TESTS=ON" "-DECHOTRACE_BUILD_BENCH=ON"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed for $buildDir" }
}

switch ($Target) {
    "cli" {
        Invoke-Configure "build\release" "Release"
        cmake --build "build\release" --target echotrace --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build failed" }
    }
    "debug" {
        Invoke-Configure "build\debug" "Debug"
        cmake --build "build\debug" --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build failed" }
        ctest --test-dir "build\debug" --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "Tests failed" }
    }
    "tests" {
        Invoke-Configure "build\debug" "Debug"
        cmake --build "build\debug" --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build failed" }
        ctest --test-dir "build\debug" --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "Tests failed" }
    }
    "bench" {
        Invoke-Configure "build\release" "Release"
        cmake --build "build\release" --target echotrace_bench --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build failed" }
        & ".\build\release\bin\echotrace_bench.exe"
        if ($LASTEXITCODE -ne 0) { throw "Benchmark failed" }
    }
    "clean" {
        if (Test-Path "build") { Remove-Item -Recurse -Force "build" }
    }
    default {
        throw "Unknown target '$Target'. Expected: cli, debug, tests, bench, clean."
    }
}
