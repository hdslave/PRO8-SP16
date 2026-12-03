"""Pack the indexed faceplate print into the binary without a runtime image decoder."""
import struct
import sys
from pathlib import Path

source, target = map(Path, sys.argv[1:])
bmp = source.read_bytes()
start, = struct.unpack_from("<I", bmp, 10)
header, w, h, planes, depth, compression = struct.unpack_from("<IiiHHI", bmp, 14)
if bmp[:2] != b"BM" or (header, planes, depth, compression) != (40, 1, 8, 0) or w <= 0 or not h:
    raise ValueError("Expected an uncompressed 8-bit Windows bitmap")
palette = [f"0xff{r:02x}{g:02x}{b:02x}" for b, g, r, _ in struct.iter_unpack("BBBB", bmp[54:start])]
stride = (w + 3) & ~3
rows = [bmp[start + y * stride:start + y * stride + w] for y in range(abs(h))]
if h > 0:
    rows.reverse()
if len(rows[-1]) != w:
    raise ValueError("Truncated faceplate print")
target.write_text("\n".join([
    "#pragma once", "#include <cstdint>", "namespace pro8sp16::plate {",
    f"inline constexpr int width = {w}, height = {abs(h)};",
    "inline constexpr uint32_t palette[] = {" + ",".join(palette) + "};",
    "inline constexpr uint8_t pixels[] = {",
    *[",".join(map(str, row)) + "," for row in rows],
    "};", "}", "",
]))
