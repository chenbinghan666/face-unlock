# 停止并卸载后台识别程序，同时删除录入的人脸数据。
param([string]$Target = (Join-Path $HOME 'FaceUnlock'))
if (-not (Test-Path "$Target\unlock_agent.py")) { throw "$Target 里没有找到后台识别程序" }
Get-CimInstance Win32_Process -Filter "Name like 'python%'" |
    Where-Object { $_.CommandLine -and $_.CommandLine.Contains("$Target\unlock_agent.py") } |
    ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
Start-Sleep -Seconds 1
$link = "$([Environment]::GetFolderPath('Startup'))\FaceUnlock.lnk"
if ($Target -eq (Join-Path $HOME 'FaceUnlock') -and (Test-Path $link)) { Remove-Item $link }
foreach ($name in '.venv', 'models', 'faces', '__pycache__', 'face_unlock.py', 'winsession.py', 'unlock_agent.py',
                  'requirements.txt', 'agent.log', 'agent.log.1', 'uninstall_agent.ps1') {
    if (Test-Path "$Target\$name") { Remove-Item "$Target\$name" -Recurse -Force }
}
if (-not (Get-ChildItem $Target -Force)) { Remove-Item $Target }
Write-Host '后台识别程序已卸载'
