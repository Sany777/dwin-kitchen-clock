#!/usr/bin/env python3
"""Host verification for DWIN BMPs, HMIConfig.bin, and DWprj.hmi."""

import os
import struct
from PIL import Image

EXPECTED_COUNT = 27
EXPECTED_BMP_BYTES = 54 + 480 * 272 * 3


def main():
    for folder in ("dwin/image", "dwin/image_graphite", "dwin/image_light"):
        files = sorted(f for f in os.listdir(folder) if f.endswith(".bmp"))
        assert len(files) == EXPECTED_COUNT, f"{folder}: expected {EXPECTED_COUNT}, got {len(files)}"
        for f in files:
            path = os.path.join(folder, f)
            assert os.path.getsize(path) == EXPECTED_BMP_BYTES, f"{path}: bad BMP byte size"
            with Image.open(path) as im:
                assert im.size == (480, 272), f"{path}: bad dimensions {im.size}"
                assert im.mode == "RGB", f"{path}: bad mode {im.mode}"

    data = open("dwin/HMIConfig.bin", "rb").read()
    assert len(data) >= 18 and len(data) % 16 == 2, f"HMIConfig.bin bad size {len(data)}"
    assert data[-2:] == b"\xff\xff", "HMIConfig.bin missing 0xFFFF trailer"

    records = (len(data) - 2) // 16
    seen_pics = set()
    for i in range(records):
        pic, x1, y1, x2, y2, to_pic, dmode, khi, klo = struct.unpack(
            ">HHHHHHHBB", data[i * 16 : (i + 1) * 16]
        )
        assert 0 <= pic < EXPECTED_COUNT, f"Invalid pic_id {pic}"
        assert 0 <= x1 < x2 <= 480, f"Invalid X range ({x1},{x2}) on pic {pic}"
        assert 0 <= y1 < y2 <= 272, f"Invalid Y range ({y1},{y2}) on pic {pic}"
        if to_pic != 0xFF00:
            assert 0 <= to_pic < EXPECTED_COUNT, f"Invalid to_pic {to_pic} on pic {pic}"
        seen_pics.add(pic)

    assert len(seen_pics) == EXPECTED_COUNT, f"Not all screens have touch zones: {sorted(seen_pics)}"

    hmi = open("dwin/DWprj.hmi", "rb").read()
    for idx in range(EXPECTED_COUNT):
        assert f"{idx:02d}=".encode() in hmi, f"DWprj.hmi missing {idx:02d}="

    print(f"DWIN assets OK: {EXPECTED_COUNT} BMPs x 3 sets, {records} touch zones in HMIConfig.bin.")


if __name__ == "__main__":
    main()
