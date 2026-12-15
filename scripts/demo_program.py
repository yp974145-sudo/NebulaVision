"""Windows 演示和调试入口共用的程序选择规则。"""
import os
from pathlib import Path


def program(name):
    # 只按明确的启动模式选版本。缺失时由调用方报告，不回退到旧程序。
    suffix = "_cmake_debug" if os.environ.get("NEBULAVISION_CMAKE_DEBUG") == "1" else ""
    return Path(__file__).resolve().parents[1] / "bin-qt6" / (name + suffix + ".exe")
