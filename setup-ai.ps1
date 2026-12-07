param([string]$BuildDir = "$PSScriptRoot\cmake-build-debug")
$ErrorActionPreference = 'Stop'
$ai = Join-Path $BuildDir 'ai'
New-Item -ItemType Directory -Force $ai | Out-Null
$release = Invoke-RestMethod 'https://api.github.com/repos/ggml-org/llama.cpp/releases/tags/b13042'
$asset = $release.assets | Where-Object { $_.name -eq 'llama-b13042-bin-win-cuda-12.4-x64.zip' } | Select-Object -First 1
$runtime = $release.assets | Where-Object { $_.name -eq 'cudart-llama-bin-win-cuda-12.4-x64.zip' } | Select-Object -First 1
if (!$asset -or !$runtime) { throw 'Required CUDA 12.4 archives not found in b13042' }
foreach ($item in @($asset,$runtime)) { if ($item) { $zip = Join-Path $env:TEMP $item.name; curl.exe -fL --retry 3 $item.browser_download_url -o $zip; if ($LASTEXITCODE) { throw 'Download failed' }; Expand-Archive -Force $zip $ai; Remove-Item $zip } }
if (!(Test-Path (Join-Path $ai 'llama-server.exe'))) { throw 'llama-server.exe not found in extracted release' }
$model = Join-Path $ai 'model.gguf'
if (!(Test-Path $model)) { curl.exe -fL --retry 3 'https://huggingface.co/Qwen/Qwen3-4B-GGUF/resolve/main/Qwen3-4B-Q4_K_M.gguf' -o "$model.part"; if ($LASTEXITCODE) { throw 'Model download failed' }; Move-Item "$model.part" $model }
Write-Host 'AI files ready.'
