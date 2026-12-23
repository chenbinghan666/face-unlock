# 从 OpenCV 官方仓库下载人脸模型（约 39 MB），并核对 SHA-256。
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$base = 'https://github.com/opencv/opencv_zoo/raw/main/models'
$models = @{
    'face_detection_yunet/face_detection_yunet_2023mar.onnx' = '8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4'
    'face_recognition_sface/face_recognition_sface_2021dec.onnx' = '0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79'
}
New-Item -ItemType Directory -Force "$PSScriptRoot\models" | Out-Null
foreach ($path in $models.Keys) {
    $file = Join-Path "$PSScriptRoot\models" (Split-Path $path -Leaf)
    if (-not (Test-Path $file)) { Invoke-WebRequest "$base/$path" -OutFile $file -UseBasicParsing }
    if ((Get-FileHash $file -Algorithm SHA256).Hash -ne $models[$path]) {
        Remove-Item $file
        throw "校验失败，已删除: $file"
    }
    Write-Host "OK $(Split-Path $file -Leaf)"
}
