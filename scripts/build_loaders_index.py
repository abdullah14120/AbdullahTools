#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
AbdullahTool Lab - Qualcomm EDL Loader Indexer
يفحص ملفات اللودر (.bin / .elf / .mbn) ويولّد ملف فهرس loaders_index.json
للمطابقة التشفيرية التلقائية عبر HW_ID و PK_HASH واسم الموديل.
"""

import argparse
import datetime
import hashlib
import json
import os
import re
from pathlib import Path

FILENAME_STD_RX = re.compile(r"^([0-9a-fA-F]{16})_([0-9a-fA-F]{16})(?:_.*)?$")
HWID_CERT_RX = re.compile(rb"02\s+([0-9A-Fa-f]{16})\s+HW_ID")
SWID_CERT_RX = re.compile(rb"01\s+([0-9A-Fa-f]{16})\s+SW_ID")
OEMID_CERT_RX = re.compile(rb"04\s+([0-9A-Fa-f]{4})\s+OEM_ID")
CHIPSET_RX = re.compile(rb"\b(?:MSM|SDM|SM|APQ|QCM|MDM|SDA)[0-9]{3,5}\b")
VIVO_MODEL_RX = re.compile(rb"\bPD[0-9]{4}[A-Z0-9_]*\b")
OPPO_MODEL_RX = re.compile(rb"\b(?:CPH|RMX)[0-9]{4}\b")

VENDORS = [
    ("vivo", [b"vivo root ca", b"vivo attestation", b"vivo smem"]),
    ("xiaomi", [b"xiaomi", b"miui"]),
    ("oppo", [b"oppo", b"oplus"]),
    ("oneplus", [b"oneplus"]),
    ("samsung", [b"samsung"]),
    ("huawei", [b"huawei", b"hisilicon"]),
    ("lenovo", [b"lenovo", b"motorola"]),
    ("asus", [b"asus"]),
    ("nokia", [b"hmd global", b"nokia"]),
    ("zte", [b"zte"]),
    ("qualcomm", [b"qualcomm"]),
]


def detect_vendor(data_lower: bytes) -> str:
    for vendor, markers in VENDORS:
        if any(m in data_lower for m in markers):
            return vendor
    return "unknown"


def detect_memory_type(data: bytes, filename_lower: str) -> str:
    if "ufs" in filename_lower:
        return "ufs"
    if "emmc" in filename_lower:
        return "emmc"
    has_ufs = b"UFS" in data or b"ufs_init" in data or b"mem_type\":\"UFS" in data
    has_emmc = b"eMMC" in data or b"emmc" in data or b"mem_type\":\"eMMC" in data
    if has_ufs and not has_emmc:
        return "ufs"
    if has_emmc and not has_ufs:
        return "emmc"
    if has_ufs and has_emmc:
        return "emmc/ufs"
    return "unknown"


def extract_loader_metadata(file_path: Path, root_dir: Path, base_url: str) -> dict:
    raw = file_path.read_bytes()
    raw_lower = raw.lower()
    rel_path = file_path.relative_to(root_dir).as_posix()
    name = file_path.name

    hwid = ""
    pkhash8 = ""
    m_fn = FILENAME_STD_RX.match(file_path.stem)
    if m_fn:
        hwid = m_fn.group(1).lower()
        pkhash8 = m_fn.group(2).lower()

    m_hw = HWID_CERT_RX.search(raw)
    if m_hw and not hwid:
        hwid = m_hw.group(1).decode("ascii", errors="ignore").lower()

    m_sw = SWID_CERT_RX.search(raw)
    swid = m_sw.group(1).decode("ascii", errors="ignore").lower() if m_sw else ""

    m_oem = OEMID_CERT_RX.search(raw)
    oemid = m_oem.group(1).decode("ascii", errors="ignore").lower() if m_oem else ""

    chipsets = sorted({c.decode("ascii", errors="ignore") for c in CHIPSET_RX.findall(raw)})[:8]
    models = sorted(
        {m.decode("ascii", errors="ignore") for m in VIVO_MODEL_RX.findall(raw)}
        | {m.decode("ascii", errors="ignore") for m in OPPO_MODEL_RX.findall(raw)}
    )[:12]

    vendor = detect_vendor(raw_lower)
    mem_type = detect_memory_type(raw, name.lower())
    sha256_hex = hashlib.sha256(raw).hexdigest()

    entry = {
        "filename": name,
        "relative_path": rel_path,
        "size_bytes": len(raw),
        "sha256": sha256_hex,
        "hwid": hwid,
        "pkhash8": pkhash8,
        "swid": swid,
        "oemid": oemid,
        "vendor": vendor,
        "memory": mem_type,
        "chipsets": chipsets,
        "models": models,
    }
    if base_url:
        entry["download_url"] = base_url.rstrip("/") + "/" + rel_path
    return entry


def main():
    parser = argparse.ArgumentParser(description="Build loaders_index.json for AbdullahTool Lab")
    parser.add_argument("--dir", required=True, help="Directory containing Qualcomm loader files")
    parser.add_argument("--out", required=True, help="Output path for loaders_index.json")
    parser.add_argument("--base-url", default="", help="Optional raw download base URL (e.g. GitHub raw URL)")
    args = parser.parse_args()

    root_dir = Path(args.dir)
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    loaders = []
    by_key = {}

    if root_dir.exists():
        exts = {".bin", ".elf", ".mbn"}
        for p in sorted(root_dir.rglob("*")):
            if p.is_file() and p.suffix.lower() in exts and p.stat().st_size > 4096:
                try:
                    meta = extract_loader_metadata(p, root_dir, args.base_url)
                    loaders.append(meta)
                    if meta["hwid"] and meta["pkhash8"]:
                        key = f"{meta['hwid']}_{meta['pkhash8']}"
                        by_key.setdefault(key, []).append(meta["relative_path"])
                except Exception as exc:
                    print(f"[WARN] Skipped {p.name}: {exc}")

    index_obj = {
        "schema_version": 1,
        "generated_at": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "total_loaders": len(loaders),
        "base_url": args.base_url,
        "by_hwid_pkhash": by_key,
        "loaders": loaders,
    }

    out_path.write_text(json.dumps(index_obj, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"[OK] Indexed {len(loaders)} loaders -> {out_path}")


if __name__ == "__main__":
    main()
