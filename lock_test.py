"""测试锁屏状态下能否调用摄像头并认出人脸。

运行后 3 秒自动锁屏，请看着摄像头约 15 秒，再用 PIN 或密码解锁查看结果。
"""
import ctypes
import sys
import time

import face_unlock as fu
from winsession import is_locked

ATTEMPTS = 3
SECONDS_PER_ATTEMPT = 3

user32 = ctypes.WinDLL("user32", use_last_error=True)


def attempt(engine, people):
    """打开一次摄像头，统计画面、人脸和识别情况。"""
    result = {"locked": is_locked(), "open_s": None, "frames": 0, "brightness": 0.0,
              "faces": 0, "matched": 0, "best": -1.0, "error": ""}
    camera = None
    try:
        start = time.monotonic()
        camera = fu.open_camera(0)
        result["open_s"] = time.monotonic() - start
        deadline = time.monotonic() + SECONDS_PER_ATTEMPT
        while time.monotonic() < deadline:
            ok, frame = camera.read()
            if not ok:
                time.sleep(0.05)
                continue
            result["frames"] += 1
            result["brightness"] = max(result["brightness"], float(frame.mean()))
            faces = engine.detect(frame)
            if faces:
                name, score = fu.best_match(engine.embed(frame, faces[0]), people)
                result["faces"] += 1
                result["matched"] += bool(name)
                result["best"] = max(result["best"], score)
    except Exception as error:  # 测试程序：记录任何失败原因
        result["error"] = str(error)
    finally:
        if camera is not None:
            camera.release()
    result["locked"] = result["locked"] and is_locked()
    return result


def conclusion(results):
    locked = [r for r in results if r["locked"]]
    if not locked:
        return "无效：测试期间没有保持锁屏，请重新测试，并等约 15 秒再解锁。"
    if any(r["matched"] for r in locked):
        return "成功：锁屏时可以调用摄像头，并认出了你。"
    if any(r["faces"] for r in locked):
        return "部分成功：锁屏时摄像头可用，看到了人脸，但没认出是你。"
    if any(r["brightness"] > 5 for r in locked):
        return "部分成功：锁屏时摄像头有画面，但没有看到人脸。"
    return "失败：锁屏时拿不到摄像头画面。"


def main():
    people = fu.require_people()
    engine = fu.FaceEngine()
    print("3 秒后自动锁屏。请看着摄像头约 15 秒，再解锁。")
    time.sleep(3)
    if not user32.LockWorkStation():
        raise ctypes.WinError(ctypes.get_last_error())
    deadline = time.monotonic() + 10
    while not is_locked():
        if time.monotonic() > deadline:
            raise RuntimeError("没有检测到锁屏")
        time.sleep(0.2)
    results = []
    for _ in range(ATTEMPTS):
        time.sleep(1)
        results.append(attempt(engine, people))
    for number, r in enumerate(results, 1):
        opened = "未打开" if r["open_s"] is None else f"{r['open_s']:.1f} 秒打开"
        print(f"第 {number} 次: 锁屏={'是' if r['locked'] else '否'} {opened} 画面={r['frames']} "
              f"亮度={r['brightness']:.0f} 人脸={r['faces']} 认出={r['matched']} "
              f"最高分={r['best']:.2f} {r['error']}")
    print(conclusion(results))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, OSError) as error:
        print(f"错误: {error}", file=sys.stderr)
        sys.exit(2)
