"""人脸录入与识别（人脸解锁第 1 步）。

用法:
    python face_unlock.py enroll 名字     录入人脸
    python face_unlock.py recognize       实时识别，按 Q 退出
    python face_unlock.py verify          无窗口验证，认出返回 0，否则返回 1
    python face_unlock.py list            列出已录入的人
    python face_unlock.py delete 名字     删除某人
"""
import argparse
import logging
import re
import sys
import time
from pathlib import Path

import cv2
import numpy as np

log = logging.getLogger("agent")
ROOT = Path(__file__).resolve().parent
DETECTOR_MODEL = ROOT / "models" / "face_detection_yunet_2023mar.onnx"
RECOGNIZER_MODEL = ROOT / "models" / "face_recognition_sface_2021dec.onnx"
FACES_DIR = ROOT / "faces"

THRESHOLD = 0.45      # 余弦相似度阈值，越高越严格（SFace 官方参考值 0.363）
SAMPLES = 20          # 录入时采集的样本数
NEED_FRAMES = 3       # 连续多少帧认出同一个人才算通过
MIN_FACE = 90         # 小于这个像素宽度的脸忽略（离得太远）


class FaceEngine:
    """检测人脸并提取归一化特征向量。"""

    def __init__(self):
        for path in (DETECTOR_MODEL, RECOGNIZER_MODEL):
            if not path.exists():
                raise FileNotFoundError(f"缺少模型文件: {path}")
        self.detector = cv2.FaceDetectorYN.create(str(DETECTOR_MODEL), "", (320, 320), 0.85)
        self.recognizer = cv2.FaceRecognizerSF.create(str(RECOGNIZER_MODEL), "")

    def detect(self, frame):
        """返回足够大的人脸，按面积从大到小排序。"""
        height, width = frame.shape[:2]
        self.detector.setInputSize((width, height))
        _, faces = self.detector.detect(frame)
        if faces is None:
            return []
        faces = [f for f in faces if f[2] >= MIN_FACE]
        return sorted(faces, key=lambda f: f[2] * f[3], reverse=True)

    def embed(self, frame, face):
        aligned = self.recognizer.alignCrop(frame, face)
        return normalize(self.recognizer.feature(aligned).flatten())


def normalize(vector):
    return vector / max(float(np.linalg.norm(vector)), 1e-12)


def check_name(name):
    if not re.fullmatch(r"[\w-]{1,40}", name):
        raise ValueError("名字只能包含文字、数字、下划线和短横线，最长 40 个字符")
    return name


def load_people(directory=None):
    directory = directory or FACES_DIR
    return {p.stem: np.load(p) for p in sorted(directory.glob("*.npy"))}


def best_match(feature, people, threshold=THRESHOLD):
    """返回 (名字或 None, 分数)。分数取与该人最相近的 5 个样本的平均值。"""
    best_name, best_score = None, -1.0
    for name, samples in people.items():
        score = float(np.sort(samples @ feature)[-5:].mean())
        if score > best_score:
            best_name, best_score = name, score
    return (best_name if best_score >= threshold else None), best_score


def open_camera(index, wait=4.0):
    """打开摄像头并确认能读到画面；锁屏瞬间可能暂时打不开，所以会重试并轮换接口。"""
    deadline = time.monotonic() + wait
    failures = []
    while True:
        for name, backend in (("DSHOW", cv2.CAP_DSHOW), ("MSMF", cv2.CAP_MSMF)):
            camera = cv2.VideoCapture(index, backend)
            if camera.isOpened() and camera.read()[0]:
                if failures:
                    log.info("摄像头重试后打开: %s，之前失败 %s", name, failures)
                return camera
            failures.append(f"{name}{'无画面' if camera.isOpened() else '打不开'}")
            camera.release()
        if time.monotonic() >= deadline:
            raise RuntimeError(f"摄像头 {index} 不可用，请检查是否被占用或被隐私设置禁止: {failures}")
        time.sleep(0.5)


def draw(frame, face, text, color):
    x, y, w, h = face[:4].astype(int)
    cv2.rectangle(frame, (x, y), (x + w, y + h), color, 2)
    # OpenCV 自带字体不支持中文，画面上只显示 ASCII
    cv2.putText(frame, text.encode("ascii", "replace").decode(), (x, max(y - 10, 20)),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, color, 2)


def quit_pressed():
    return cv2.waitKey(1) & 0xFF in (ord("q"), 27)


def enroll(name, camera_index):
    check_name(name)
    engine = FaceEngine()
    camera = open_camera(camera_index)
    samples, last = [], 0.0
    print("请看着摄像头，慢慢左右、上下转动头部。按 Q 取消。")
    try:
        while len(samples) < SAMPLES:
            ok, frame = camera.read()
            if not ok:
                raise RuntimeError("读取摄像头画面失败")
            faces = engine.detect(frame)
            if len(faces) == 1:
                if time.monotonic() - last >= 0.3:
                    samples.append(engine.embed(frame, faces[0]))
                    last = time.monotonic()
                draw(frame, faces[0], f"{len(samples)}/{SAMPLES}", (0, 200, 0))
            else:
                for face in faces:
                    draw(frame, face, "one face only", (0, 0, 255))
            cv2.imshow("Enroll", frame)
            if quit_pressed():
                print("已取消，没有保存。")
                return 1
    finally:
        camera.release()
        cv2.destroyAllWindows()
    FACES_DIR.mkdir(exist_ok=True)
    np.save(FACES_DIR / f"{name}.npy", np.stack(samples))
    print(f"已录入 {name}。")
    return 0


def recognize(camera_index, threshold):
    people = require_people()
    engine = FaceEngine()
    camera = open_camera(camera_index)
    try:
        while True:
            ok, frame = camera.read()
            if not ok:
                raise RuntimeError("读取摄像头画面失败")
            for face in engine.detect(frame):
                name, score = best_match(engine.embed(frame, face), people, threshold)
                color = (0, 200, 0) if name else (0, 0, 255)
                draw(frame, face, f"{name or 'unknown'} {score:.2f}", color)
            cv2.imshow("Recognize", frame)
            if quit_pressed():
                return 0
    finally:
        camera.release()
        cv2.destroyAllWindows()


def verify(camera_index, threshold, timeout, engine=None, should_stop=lambda: False,
           on_match=lambda name: None):
    """在 timeout 秒内连续 NEED_FRAMES 帧认出同一人则返回名字，否则返回 None。

    should_stop 返回 True 时提前结束。认出后先调用 on_match，再关闭摄像头（关闭约需 0.4 秒）。
    """
    people = require_people()
    engine = engine or FaceEngine()
    camera = open_camera(camera_index)
    streak_name, streak = None, 0
    deadline = time.monotonic() + timeout
    try:
        while time.monotonic() < deadline and not should_stop():
            ok, frame = camera.read()
            if not ok:
                raise RuntimeError("读取摄像头画面失败")
            faces = engine.detect(frame)
            name = None
            if faces:  # 只看最近（最大）的那张脸
                name, _ = best_match(engine.embed(frame, faces[0]), people, threshold)
            streak = streak + 1 if name and name == streak_name else int(bool(name))
            streak_name = name
            if streak >= NEED_FRAMES:
                on_match(name)
                return name
        return None
    finally:
        camera.release()


def require_people():
    people = load_people()
    if not people:
        raise RuntimeError("还没有录入人脸，请先运行: python face_unlock.py enroll 名字")
    return people


def main():
    parser = argparse.ArgumentParser(description="人脸录入与识别")
    parser.add_argument("--camera", type=int, default=0, help="摄像头编号，默认 0")
    parser.add_argument("--threshold", type=float, default=THRESHOLD, help="越高越严格")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("enroll", help="录入人脸").add_argument("name")
    commands.add_parser("recognize", help="实时识别")
    commands.add_parser("verify", help="无窗口验证").add_argument("--timeout", type=float, default=8)
    commands.add_parser("list", help="列出已录入的人")
    commands.add_parser("delete", help="删除某人").add_argument("name")
    args = parser.parse_args()

    try:
        if args.command == "enroll":
            return enroll(args.name, args.camera)
        if args.command == "recognize":
            return recognize(args.camera, args.threshold)
        if args.command == "verify":
            name = verify(args.camera, args.threshold, args.timeout)
            print(f"通过: {name}" if name else "未通过")
            return 0 if name else 1
        if args.command == "list":
            print("\n".join(load_people()) or "还没有录入人脸")
            return 0
        path = FACES_DIR / f"{check_name(args.name)}.npy"
        if not path.exists():
            print(f"没有找到 {args.name}")
            return 1
        path.unlink()
        print(f"已删除 {args.name}")
        return 0
    except (RuntimeError, ValueError, FileNotFoundError) as error:
        print(f"错误: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
