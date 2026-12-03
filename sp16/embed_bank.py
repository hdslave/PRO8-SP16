"""Embed PRO8's checked-in factory bank without adding file I/O to the plug-in."""
import json
import sys
from pathlib import Path


def unpack(message):
    decoded = []
    for start in range(0, len(message), 8):
        high = message[start]
        for bit, low in enumerate(message[start + 1:start + 8]):
            decoded.append(low | (((high >> bit) & 1) << 7))
    return decoded


source, output = map(Path, sys.argv[1:])
patches = {}
effects = {}
for message in source.read_bytes().split(b"\xf7"):
    if message.startswith(b"\xf0\x00\x20\x32\x00\x01\x24\x00\x78"):
        number = message[9] | (message[10] << 7)
        patch = unpack(message[11:])
        if len(patch) != 173 or patch[4] != 0x6F or number in patches:
            raise ValueError(f"Unexpected factory patch format at slot {number}")
        patches[number] = patch
    elif message.startswith(b"\xf0\x7dP8FX\x01"):
        number = message[7] | (message[8] << 7)
        data = unpack(message[9:])
        if len(data) != 40:
            raise ValueError(f"Unexpected factory FX format at slot {number}")
        effects[number] = [data[i] | (data[i + 1] << 8) for i in range(0, 40, 2)]
    elif message:
        raise ValueError("Unknown factory bank message")

if len(patches) != 100 or sorted(patches) != list(range(100)):
    raise ValueError("Expected all 100 PRO8 factory slots")

lines = ["// Generated from PRO8's factory bank.", "constexpr FactoryPatch factoryBank[] = {"]
for number, patch in sorted(patches.items()):
    name = bytes(patch[150:166]).split(b"\0")[0].decode("ascii").strip() or f"Patch {number + 1:03}"
    patch_data = ", ".join(map(str, patch))
    fx_data = ", ".join(map(str, effects[number])) if number in effects else ""
    lines.append(f'    {{"a{number:02}", {json.dumps(name)}, {{{patch_data}}}, '
                 f'{"true" if fx_data else "false"}, {{{fx_data}}}}},')
output.write_text("\n".join(lines + ["};", ""]), encoding="utf-8")
