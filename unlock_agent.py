"""后台识别程序：锁屏后按任意键或动鼠标，就开始识别；认出后发出解锁信号。

解锁信号是命名事件 Local\\FaceUnlockApproved，由 Credential Provider 接收。
没有安装解锁组件时，本程序只记录结果，不会真正解锁。按 Ctrl+C 退出。
"""
import ctypes
import logging
import logging.handlers
import sys
import time
from ctypes import wintypes

import face_unlock as fu
from winsession import is_locked

EVENT_NAME = "Local\\FaceUnlockApproved"
MUTEX_NAME = "Local\\FaceUnlockAgent"
GRACE = 1.0           # 锁屏后这么多秒内的输入不算，避免刚锁上又解开
SCAN_SECONDS = 8.0    # 每次触发后最多识别多久
UNLOCK_WAIT = 10.0    # 发出信号后等待系统解锁的时间
POLL = 0.05
ERROR_ALREADY_EXISTS = 183

log = logging.getLogger("agent")
user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateEventW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.BOOL, wintypes.LPCWSTR]
kernel32.CreateEventW.restype = wintypes.HANDLE
kernel32.CreateMutexW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR]
kernel32.CreateMutexW.restype = wintypes.HANDLE
kernel32.SetEvent.argtypes = [wintypes.HANDLE]
kernel32.ResetEvent.argtypes = [wintypes.HANDLE]


class LastInputInfo(ctypes.Structure):
    _fields_ = [("size", wintypes.UINT), ("tick", wintypes.DWORD)]


def last_input():
    """最近一次键盘或鼠标输入的时间戳，只用来比较是否变化。"""
    info = LastInputInfo(ctypes.sizeof(LastInputInfo), 0)
    if not user32.GetLastInputInfo(ctypes.byref(info)):
        raise ctypes.WinError(ctypes.get_last_error())
    return info.tick


def wait_while(condition, seconds=None):
    """等到 condition 不成立返回 True；超时返回 False。"""
    deadline = None if seconds is None else time.monotonic() + seconds
    while condition():
        if deadline is not None and time.monotonic() >= deadline:
            return False
        time.sleep(POLL)
    return True


def handle_lock(engine, event):
    """处理一次锁屏，直到系统解锁才返回。"""
    log.info("已锁屏，等待按键或鼠标")
    if wait_while(is_locked, GRACE):
        return
    seen = last_input()
    while is_locked():
        if last_input() == seen:
            time.sleep(POLL)
            continue
        log.info("检测到输入，开始识别")
        start = time.monotonic()
        name = None

        def approve(who):
            if is_locked():
                kernel32.SetEvent(event)
                log.info("认出 %s，发出解锁信号（用时 %.2f 秒）", who, time.monotonic() - start)

        try:
            name = fu.verify(0, fu.THRESHOLD, SCAN_SECONDS, engine, lambda: not is_locked(), approve)
        except (RuntimeError, OSError) as error:
            log.warning("识别出错: %s", error)
        if name:
            if not wait_while(is_locked, UNLOCK_WAIT):
                log.info("系统没有解锁，请检查解锁组件是否已安装")
            kernel32.ResetEvent(event)  # 不留下过期的信号
        elif is_locked():
            log.info("没有认出，再次按键可重试")
        seen = last_input()  # 识别期间的输入不重复触发


def main():
    handlers = [logging.handlers.RotatingFileHandler(
        fu.ROOT / "agent.log", maxBytes=500_000, backupCount=1, encoding="utf-8")]
    if sys.stderr:  # 用 pythonw 无窗口运行时没有 stderr
        handlers.append(logging.StreamHandler())
    logging.basicConfig(level=logging.INFO, format="%(asctime)s.%(msecs)03d %(message)s",
                        datefmt="%m-%d %H:%M:%S", handlers=handlers)
    mutex = kernel32.CreateMutexW(None, False, MUTEX_NAME)
    if not mutex or ctypes.get_last_error() == ERROR_ALREADY_EXISTS:
        raise RuntimeError("后台程序已经在运行")
    event = kernel32.CreateEventW(None, False, False, EVENT_NAME)
    if not event:
        raise ctypes.WinError(ctypes.get_last_error())
    fu.require_people()
    engine = fu.FaceEngine()
    log.info("后台程序已启动，按 Win+L 锁屏即可测试")
    while True:
        try:
            if is_locked():
                handle_lock(engine, event)
                log.info("已解锁")
        except (RuntimeError, OSError) as error:  # 临时错误不应让后台程序退出
            log.warning("出错，5 秒后继续: %s", error)
            time.sleep(5)
        time.sleep(POLL)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("已退出")
    except (RuntimeError, OSError) as error:
        log.error("无法启动: %s", error)
        sys.exit(2)
