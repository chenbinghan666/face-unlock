# 安装解锁组件。需要管理员权限。请先在虚拟机里测试。
#Requires -RunAsAdministrator
param([string]$User = $env:USERNAME)
$ErrorActionPreference = 'Stop'
# 用 sudo 或双击运行时窗口会自动关闭，所以出错和完成后都停一下
trap { Write-Host "安装失败: $_" -ForegroundColor Red; Read-Host '按回车关闭'; exit 1 }
$clsid = '{7B1E5C52-3F0A-4D6E-9A57-2C8D41F6E0B3}'
$target = Join-Path $env:ProgramFiles 'FaceUnlock'

& "$PSScriptRoot\build\setup.exe" $User
if ($LASTEXITCODE) { throw '密码没有保存，已停止安装' }

New-Item -ItemType Directory -Force $target | Out-Null
Copy-Item "$PSScriptRoot\build\FaceUnlockProvider.dll", "$PSScriptRoot\build\setup.exe", "$PSScriptRoot\uninstall.ps1" $target -Force

$com = "HKLM:\SOFTWARE\Classes\CLSID\$clsid"
New-Item "$com\InprocServer32" -Force | Out-Null
Set-ItemProperty $com '(default)' 'FaceUnlock'
Set-ItemProperty "$com\InprocServer32" '(default)' "$target\FaceUnlockProvider.dll"
Set-ItemProperty "$com\InprocServer32" 'ThreadingModel' 'Apartment'
$provider = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\$clsid"
New-Item $provider -Force | Out-Null
Set-ItemProperty $provider '(default)' 'FaceUnlock'
Write-Host "已安装。卸载请用管理员身份运行: $target\uninstall.ps1"
Read-Host '按回车关闭'
