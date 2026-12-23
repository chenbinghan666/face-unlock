# 卸载解锁组件，并删除保存的密码。需要管理员权限，安全模式下也能运行。
#Requires -RunAsAdministrator
$clsid = '{7B1E5C52-3F0A-4D6E-9A57-2C8D41F6E0B3}'
$target = Join-Path $env:ProgramFiles 'FaceUnlock'
# 先取消注册，这样即使后面出错，登录界面也不会再加载它
foreach ($key in "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\$clsid",
                 "HKLM:\SOFTWARE\Classes\CLSID\$clsid") {
    if (Test-Path $key) { Remove-Item $key -Recurse -Force }
}
if (Test-Path "$target\setup.exe") { & "$target\setup.exe" /delete }
foreach ($name in 'FaceUnlockProvider.dll', 'setup.exe', 'uninstall.ps1') {
    if (Test-Path "$target\$name") { Remove-Item "$target\$name" -Force }
}
if ((Test-Path $target) -and -not (Get-ChildItem $target)) { Remove-Item $target }
Write-Host '已卸载'
