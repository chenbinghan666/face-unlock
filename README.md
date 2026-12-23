# face-unlock

用普通摄像头给 Windows 加上人脸解锁，适合没有 Windows Hello 红外摄像头的电脑。

> **安全性低于 Windows Hello。** 没有活体检测，别人用你的照片就可能解锁。
> 登录密码会保存在本机的 LSA 机密区，拿到管理员权限的程序可以读出。请只用于学习或个人用途。

## 工作原理

1. `unlock_agent.py` 登录后在后台运行。锁屏后按键或动鼠标，就打开摄像头识别。
2. 用 OpenCV 的 YuNet 检测人脸，用 SFace 识别身份，连续 3 帧认出同一人才算通过。
3. 认出后触发命名事件 `Local\FaceUnlockApproved`。
4. `credential_provider` 里的 Credential Provider 收到信号，把保存的密码提交给 Windows 完成解锁。

原有的 PIN 和密码登录不受影响。

## 环境要求

- 64 位 Windows 11，普通摄像头
- Python 3.12
- MinGW-w64 的 `g++`（编译解锁组件）
- 有密码的本地账户，或没有设成"无密码"的微软账户

## 安装

解锁组件由登录界面直接加载，**请先在虚拟机里测试**，并确认 PIN 或密码能正常登录。以下命令都在项目文件夹里运行。

```powershell
# 1. 准备环境和模型
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
powershell -ExecutionPolicy Bypass -File .\download_models.ps1

# 2. 录入人脸，再看识别效果（按 Q 退出）
.\.venv\Scripts\python.exe face_unlock.py enroll me
.\.venv\Scripts\python.exe face_unlock.py recognize

# 3. 安装后台程序到 $HOME\FaceUnlock，并设置登录后自动启动
powershell -ExecutionPolicy Bypass -File .\install_agent.ps1

# 4. 编译解锁组件，并运行离线测试
powershell -ExecutionPolicy Bypass -File .\credential_provider\build.ps1
```

最后在**管理员终端**里安装解锁组件，按提示输入账户密码（不是 PIN）：

```powershell
powershell -ExecutionPolicy Bypass -File .\credential_provider\install.ps1 -User 你的用户名
```

虚拟机里没有摄像头时，可以用 `credential_provider\signal_test.ps1` 代替人脸识别发出信号。

## 卸载

```powershell
# 管理员终端：卸载解锁组件，删除保存的密码。登录界面出问题时，可在安全模式里运行
powershell -ExecutionPolicy Bypass -File "$env:ProgramFiles\FaceUnlock\uninstall.ps1"

# 普通终端：卸载后台程序，删除人脸数据
powershell -ExecutionPolicy Bypass -File "$HOME\FaceUnlock\uninstall_agent.ps1"
```

## 已知限制

- 开机后的第一次登录仍要用 PIN 或密码。
- 光线太暗时认不出人脸。
- 修改账户密码后，要重新运行 `credential_provider\install.ps1`。
- 从按键到发出解锁信号约 1～2 秒，主要是摄像头的启动时间。

运行日志在 `$HOME\FaceUnlock\agent.log`。

## 许可证

本项目代码使用 [MIT 许可证](LICENSE)。人脸模型从 [OpenCV Zoo](https://github.com/opencv/opencv_zoo) 下载，遵循各自的许可证。
