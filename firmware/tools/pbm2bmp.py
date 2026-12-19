#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把 PBM(P4) 转成 24 位 BMP，方便在电脑上直接看。

    python3 tools/pbm2bmp.py build/ambient.pbm build/ambient.bmp
"""

import struct
import sys


def read_pbm(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if not data.startswith(b"P4"):
        raise ValueError("只支持 P4 位图")
    pos = 2
    values = []
    while len(values) < 2:
        while pos < len(data) and data[pos : pos + 1].isspace():
            pos += 1
        if data[pos : pos + 1] == b"#":
            while pos < len(data) and data[pos : pos + 1] != b"\n":
                pos += 1
            continue
        start = pos
        while pos < len(data) and not data[pos : pos + 1].isspace():
            pos += 1
        values.append(int(data[start:pos]))
    pos += 1
    width, height = values
    stride = (width + 7) // 8
    rows = data[pos : pos + stride * height]
    return width, height, stride, rows


def write_bmp(path, width, height, stride, rows):
    row_bytes = (width * 3 + 3) & ~3
    pixel_data = bytearray()
    # BMP 自下而上
    for y in range(height - 1, -1, -1):
        row = rows[y * stride : (y + 1) * stride]
        line = bytearray()
        for x in range(width):
            bit = (row[x >> 3] >> (7 - (x & 7))) & 1
            value = 0 if bit else 255
            line += bytes((value, value, value))
        line += b"\x00" * (row_bytes - width * 3)
        pixel_data += line

    file_header = b"BM" + struct.pack("<IHHI", 54 + len(pixel_data), 0, 0, 54)
    info_header = struct.pack(
        "<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(pixel_data), 2835, 2835, 0, 0
    )
    with open(path, "wb") as fh:
        fh.write(file_header + info_header + pixel_data)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    width, height, stride, rows = read_pbm(argv[1])
    write_bmp(argv[2], width, height, stride, rows)
    print("%s -> %s (%dx%d)" % (argv[1], argv[2], width, height))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
