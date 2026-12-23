# 把后台识别程序安装到固定位置，并在登录后自动启动。用普通权限运行，不需要管理员。
param([string]$Target = (Join-Path $HOME 'FaceUnlock'), [switch]$NoStartup)
$ErrorActionPreference = 'Stop'
if ((Test-Path $Target) -and -not (Test-Path "$Target\unlock_agent.py")) {
    throw "$Target 已存在，而且不是本程序的文件夹，请用 -Target 指定别的位置"
}
if (-not (Test-Path "$PSScriptRoot\faces\*.npy")) { throw '还没有录入人脸' }

function Get-Agent {
    Get-CimInstance Win32_Process -Filter "Name like 'python%'" |
        Where-Object { $_.CommandLine -and $_.CommandLine.Contains("$Target\unlock_agent.py") }
}
Get-Agent | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Force $Target | Out-Null
foreach ($name in 'face_unlock.py', 'winsession.py', 'unlock_agent.py', 'requirements.txt', 'uninstall_agent.ps1') {
    Copy-Item "$PSScriptRoot\$name" $Target -Force
}
foreach ($name in 'models', 'faces') {
    New-Item -ItemType Directory -Force "$Target\$name" | Out-Null
    Copy-Item "$PSScriptRoot\$name\*" "$Target\$name" -Force
}
if (-not (Test-Path "$Target\.venv\Scripts\pythonw.exe")) {
    python -m venv "$Target\.venv"
    if ($LASTEXITCODE) { throw '创建 Python 环境失败' }
}
& "$Target\.venv\Scripts\python.exe" -m pip install --disable-pip-version-check -q -r "$Target\requirements.txt"
if ($LASTEXITCODE) { throw '安装依赖失败' }

$python = "$Target\.venv\Scripts\pythonw.exe"
$arguments = "`"$Target\unlock_agent.py`""
if (-not $NoStartup) {
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut("$([Environment]::GetFolderPath('Startup'))\FaceUnlock.lnk")
    $link.TargetPath = $python
    $link.Arguments = $arguments
    $link.WorkingDirectory = $Target
    $link.Save()
}
Start-Process $python -ArgumentList $arguments -WorkingDirectory $Target
Start-Sleep -Seconds 4
Get-Content "$Target\agent.log" -Encoding UTF8 -Tail 1
if (-not (Get-Agent)) {
    throw '文件已安装，但后台程序没有启动。如果提示已经在运行，请先在终端里按 Ctrl+C 停掉旧的，再重新运行本脚本'
}
Write-Host "已安装到 $Target，后台程序正在运行"
