param(
  [string]$DevEco = 'D:\huawei_dev\DevEco Studio',
  [string]$Device = '',
  [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
$proj = $PSScriptRoot
$bpPath = Join-Path $proj 'build-profile.json5'
$bp = Get-Content -LiteralPath $bpPath -Raw
if ($bp -notmatch '"signingConfigs"\s*:\s*\[\s*\{') {
  Write-Host '工程还没有签名配置，无法安装到鸿蒙手机。' -ForegroundColor Yellow
  Write-Host ''
  Write-Host '请在 DevEco Studio 里做一次（只需一次）：'
  Write-Host '  1. File -> Project Structure -> Signing Configs'
  Write-Host '  2. 勾选 Automatically generate signature'
  Write-Host '  3. 登录华为开发者账号（需实名）'
  Write-Host '  4. OK'
  Write-Host ''
  Write-Host '完成后重新运行本脚本，或直接说一声，由我来构建 + 安装 + 启动。'
  exit 1
}

$hvigor = Join-Path $DevEco 'tools\hvigor\bin\hvigorw.bat'
$hdc = Join-Path $DevEco 'sdk\HarmonyOS-NEXT-DB2\openharmony\toolchains\hdc.exe'
if (-not (Test-Path -LiteralPath $hvigor)) {
  throw "未找到 hvigorw：$hvigor，请用 -DevEco 指定安装目录"
}

$env:DEVECO_SDK_HOME = Join-Path $DevEco 'sdk'
$env:JAVA_HOME = Join-Path $DevEco 'jbr'
$env:PATH = (Join-Path $DevEco 'jbr\bin') + ';' + (Join-Path $DevEco 'tools\node') + ';' + $env:PATH

Push-Location $proj
try {
  & $hvigor assembleHap --mode module -p product=default -p buildMode=debug --no-daemon
  if ($LASTEXITCODE -ne 0) {
    throw "构建失败，退出码 $LASTEXITCODE"
  }
} finally {
  Pop-Location
}

$outDir = Join-Path $proj 'entry\build\default\outputs\default'
$hap = Get-ChildItem -LiteralPath $outDir -Filter '*.hap' -ErrorAction SilentlyContinue |
  Where-Object { $_.Name -match 'signed' } |
  Sort-Object LastWriteTime -Descending |
  Select-Object -First 1

if (-not $hap) {
  throw "没有找到已签名 HAP，检查 DevEco 的 Signing Configs 是否配置成功。"
}
Write-Host "Signed HAP: $($hap.FullName)"

if ($BuildOnly) {
  return
}

$hdcArgs = @()
if ($Device.Length -gt 0) { $hdcArgs += @('-t', $Device) }
& $hdc @hdcArgs install -r $hap.FullName
if ($LASTEXITCODE -ne 0) {
  throw "安装失败，hdc 退出码 $LASTEXITCODE"
}

& $hdc @hdcArgs shell aa start -a EntryAbility -b com.cyd.words
Write-Host '已安装并启动：知匣单词'
