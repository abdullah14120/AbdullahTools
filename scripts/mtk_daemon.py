#!/usr/bin/env python3
# -*- coding: utf-8 -*-
import gc
import json
import os
import runpy
import sys
import traceback

READY_TAG = "__MTK_DAEMON__:READY"
START_TAG = "__MTK_DAEMON__:START"
DONE_TAG  = "__MTK_DAEMON__:DONE:"

def emit(line: str):
    sys.stdout.write(line + "\n")
    sys.stdout.flush()

def prewarm_mtk_modules(mtk_dir: str):
    """تحميل جميع المكتبات الثقيلة في الذاكرة مسبقاً قبل توصيل الهاتف"""
    if mtk_dir and os.path.isdir(mtk_dir) and mtk_dir not in sys.path:
        sys.path.insert(0, mtk_dir)

    # 1. تسخين libusb و pyusb و Cryptodome
    py_dir = os.path.dirname(sys.executable)
    dll_path = os.path.join(py_dir, "libusb-1.0.dll")
    try:
        import usb.core
        import usb.backend.libusb1 as libusb1
        if os.path.exists(dll_path):
            libusb1.get_backend(find_library=lambda _: dll_path)
        else:
            libusb1.get_backend()
    except Exception:
        pass

    # 2. استيراد وحدات mtkclient الثقيلة لتخزينها في sys.modules
    heavy_modules = [
        "colorama",
        "serial",
        "lz4",
        "Cryptodome.Cipher.AES",
        "Cryptodome.Hash.SHA256",
        "mtkclient.Library.mtk_class",
        "mtkclient.Library.mtk_main",
        "mtkclient.Library.Connection.usblib",
        "mtkclient.Library.DA.mtk_da_handler",
    ]
    for mod in heavy_modules:
        try:
            __import__(mod)
        except Exception:
            pass

def execute_mtk_command(mtk_script: str, args: list) -> int:
    """تنفيذ mtk.py فوراً باستخدام الوحدات المحمّلة مسبقاً في الذاكرة"""
    old_argv = sys.argv[:]
    old_cwd = os.getcwd()
    mtk_dir = os.path.dirname(os.path.abspath(mtk_script))
    exit_code = 0

    try:
        os.chdir(mtk_dir)
        sys.argv = [mtk_script] + [str(a) for a in args]
        runpy.run_path(mtk_script, run_name="__main__")
    except SystemExit as se:
        if isinstance(se.code, int):
            exit_code = se.code
        elif se.code is None:
            exit_code = 0
        else:
            emit(str(se.code))
            exit_code = 1
    except Exception:
        traceback.print_exc()
        exit_code = 1
    finally:
        sys.argv = old_argv
        try:
            os.chdir(old_cwd)
        except Exception:
            pass
        gc.collect()
        sys.stdout.flush()
        sys.stderr.flush()

    return exit_code

def main():
    mtk_script = sys.argv[1] if len(sys.argv) > 1 else ""
    mtk_dir = os.path.dirname(os.path.abspath(mtk_script)) if mtk_script else ""

    prewarm_mtk_modules(mtk_dir)
    emit(READY_TAG)

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        if line == "__QUIT__":
            break

        try:
            req = json.loads(line)
            script = req.get("script") or mtk_script
            args = req.get("args") or []
        except Exception as e:
            emit(f"ERROR: Invalid daemon JSON request: {e}")
            emit(f"{DONE_TAG}1")
            continue

        emit(START_TAG)
        code = execute_mtk_command(script, args)
        emit(f"{DONE_TAG}{code}")

if __name__ == "__main__":
    main()
