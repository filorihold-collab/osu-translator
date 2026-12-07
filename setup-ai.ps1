
param([string]$BuildDir = $PSScriptRoot)

$ErrorActionPreference = 'Stop'
$ai = Join-Path $BuildDir 'ai'

New-Item -ItemType Directory -Force $ai | Out-Null

Write-Host "Detecting hardware..." -ForegroundColor Cyan

$gpu = (Get-CimInstance Win32_VideoController).Name -join " "

$assets = @()

if ($gpu -match 'NVIDIA') {
    $backend = 'CUDA'
    $assets = @(
        'llama-b13042-bin-win-cuda-12.4-x64.zip',
        'cudart-llama-bin-win-cuda-12.4-x64.zip'
    )
}
elseif ($gpu -match 'AMD|Radeon|Intel') {
    $backend = 'Vulkan'
    $assets = @(
        'llama-b13042-bin-win-vulkan-x64.zip'
    )
}
else {
    $backend = 'CPU'
    $assets = @(
        'llama-b13042-bin-win-cpu-x64.zip'
    )
}

Write-Host "GPU: $gpu"
Write-Host "Backend: $backend" -ForegroundColor Green

$server = Join-Path $ai 'llama-server.exe'
$model = Join-Path $ai 'model.gguf'

if (!(Test-Path $server)) {

    $release = Invoke-RestMethod `
        'https://api.github.com/repos/ggml-org/llama.cpp/releases/tags/b13042'

    foreach ($name in $assets) {

        $asset = $release.assets |
            Where-Object { $_.name -eq $name } |
            Select-Object -First 1

        if (!$asset) {
            throw "Archive not found: $name"
        }

        $zip = Join-Path $env:TEMP $name

        Write-Host "Downloading $name..." -ForegroundColor Cyan

        curl.exe -fL --retry 3 $asset.browser_download_url -o $zip

        if ($LASTEXITCODE -ne 0) {
            throw "Engine download failed"
        }

        Expand-Archive -Force $zip $ai
        Remove-Item $zip -Force
    }
}

if (!(Test-Path $server)) {
    throw "AI engine installation failed"
}

if (!(Test-Path $model)) {

    Write-Host "Downloading Qwen3 4B model..." -ForegroundColor Cyan

    curl.exe -fL --retry 3 `
        'https://huggingface.co/Qwen/Qwen3-4B-GGUF/resolve/main/Qwen3-4B-Q4_K_M.gguf' `
        -o "$model.part"

    if ($LASTEXITCODE -ne 0) {
        throw "Model download failed"
    }

    Move-Item "$model.part" $model -Force
}

Set-Content -Path (Join-Path $ai 'backend.txt') -Value $backend

Write-Host ""
Write-Host "AI installation completed!" -ForegroundColor Green
