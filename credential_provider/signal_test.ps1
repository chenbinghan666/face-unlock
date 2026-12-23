# 虚拟机测试用：代替人脸识别，在锁屏后定时发出解锁信号。
param([int]$Delay = 20)
$signal = New-Object System.Threading.EventWaitHandle($false, 'AutoReset', 'Local\FaceUnlockApproved')
Write-Host "$Delay 秒后发出解锁信号。请现在按 Win+L 锁屏，再按一下空格露出登录界面。"
Start-Sleep -Seconds $Delay
[void]$signal.Set()
Start-Sleep -Seconds 10
if ($signal.WaitOne(0)) { Write-Host '信号没有被接收：解锁组件没有运行' } else { Write-Host '信号已被接收' }