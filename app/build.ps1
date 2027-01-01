param(
  [string]$DevEco = 'D:\huawei_dev\DevEco Studio',
  [switch]$Release
)

$ErrorActionPreference = 'Stop'
$proj = $PSScriptRoot
$hvigor = Join-Path $DevEco 'tools\hvigor\bin\hvigorw.bat'
if (-not (Test-Path -LiteralPath $hvigor)) {
  throw "未找到 hvigorw：$hvigor，请用 -DevEco 指定 DevEco Studio 安装目录"
}

$env:DEVECO_SDK_HOME = Join-Path $DevEco 'sdk'
$env:JAVA_HOME = Join-Path $DevEco 'jbr'
$env:PATH = (Join-Path $DevEco 'jbr\bin') + ';' + (Join-Path $DevEco 'tools\node') + ';' + $env:PATH

$mode = if ($Release) { 'release' } else { 'debug' }
Write-Host "DevEco : $DevEco"
Write-Host "SDK    : $env:DEVECO_SDK_HOME"
Write-Host "Mode   : $mode"

Push-Location $proj
try {
  & $hvigor assembleHap --mode module -p product=default -p buildMode=$mode --no-daemon
} finally {
  Pop-Location
}
