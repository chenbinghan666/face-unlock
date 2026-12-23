# 编译解锁组件，并运行离线测试。
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force build | Out-Null
$common = '-std=c++17', '-O2', '-Wall', '-static', '-D_WIN32_WINNT=0x0A00', '-DNTDDI_VERSION=0x0A000000', '-DUNICODE'
$libs = '-lole32', '-lshlwapi', '-lsecur32', '-ladvapi32', '-luuid', '-lnetapi32'
function Invoke-Gpp { & g++ @args; if ($LASTEXITCODE) { throw '编译失败' } }
Invoke-Gpp @common -shared provider.cpp provider.def -o build\FaceUnlockProvider.dll @libs
Invoke-Gpp @common -municode setup.cpp -o build\setup.exe @libs
Invoke-Gpp @common test_provider.cpp -o build\test_provider.exe @libs
& .\build\test_provider.exe
if ($LASTEXITCODE) { throw '测试失败' }
