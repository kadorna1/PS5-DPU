#!/usr/bin/env python3
"""Generate a version index from a local checkout of EchoStretch/kstuff-ng.

This does not copy or apply kernel offsets. It records only exact firmware keys
registered by set_offsets(), so the UI can label a read-only version query.
"""
from pathlib import Path
import re
import subprocess
import sys

if len(sys.argv) != 2:
    raise SystemExit("Usage: generate_kstuff_table.py /path/to/kstuff-ng")
repo = Path(sys.argv[1]).resolve()
source = (repo / "src/core/offsets.c").read_text()
registered = [int(x, 16) for x in re.findall(r"case\s+0x([0-9a-fA-F]+):\s*set_offsets_", source)]
keys = []
for key in registered:
    digits = f"{key:04x}"
    table = repo / "src/core/offsets" / f"{int(digits[:2])}_{digits[2:]}.h"
    if not table.is_file():
        continue
    contents = table.read_text()
    if re.search(r"DEF\([^,]+,\s*0\s*\)", contents) or "UNSUPPORTED_CR0_CHAIN_OFFSETS" in contents:
        continue
    keys.append(key)
if not keys:
    raise SystemExit("No registered firmware tables found")
commit = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
dest = Path(__file__).resolve().parents[1] / "src/kstuff_firmwares.h"
with dest.open("w") as out:
    out.write(f"/* kstuff-ng non-sentinel table keys at commit {commit}. Generated; no kernel offsets are copied. */\n")
    out.write("#ifndef DPU_KSTUFF_FIRMWARES_H\n#define DPU_KSTUFF_FIRMWARES_H\n#include <stdint.h>\n")
    out.write("static const uint32_t kstuff_firmwares[] = {\n")
    for start in range(0, len(keys), 12):
        out.write("  " + ", ".join(f"0x{x:04x}" for x in keys[start:start+12]) + ",\n")
    out.write("};\n#endif\n")
print(dest)
