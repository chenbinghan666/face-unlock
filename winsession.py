"""Windows 会话状态。"""
import ctypes
from ctypes import wintypes

wtsapi32 = ctypes.WinDLL("wtsapi32", use_last_error=True)


class SessionInfo(ctypes.Structure):
    """WTSINFOEXW 的开头部分；数据区按 8 字节对齐，所以 level 后有 4 字节填充。"""
    _fields_ = [("level", wintypes.DWORD), ("padding", wintypes.DWORD),
                ("session_id", wintypes.ULONG), ("state", ctypes.c_int),
                ("flags", wintypes.LONG)]


wtsapi32.WTSQuerySessionInformationW.argtypes = [
    wintypes.HANDLE, wintypes.DWORD, ctypes.c_int,
    ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(wintypes.DWORD)]
wtsapi32.WTSFreeMemory.argtypes = [ctypes.c_void_p]


def is_locked():
    """查询当前会话是否锁定。

    不能用桌面名称判断：Windows 11 的锁屏封面显示在普通的 Default 桌面上。
    """
    buffer, size = ctypes.c_void_p(), wintypes.DWORD()
    # 服务器 0 = 本机，会话 -1 = 当前会话，25 = WTSSessionInfoEx
    if not wtsapi32.WTSQuerySessionInformationW(
            None, 0xFFFFFFFF, 25, ctypes.byref(buffer), ctypes.byref(size)):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        info = SessionInfo.from_address(buffer.value)
        if info.level != 1 or info.flags not in (0, 1):
            raise RuntimeError(f"无法确定锁屏状态: level={info.level} flags={info.flags}")
        return info.flags == 0  # 0 = 已锁定，1 = 未锁定
    finally:
        wtsapi32.WTSFreeMemory(buffer)
