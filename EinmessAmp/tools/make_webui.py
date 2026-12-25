#!/usr/bin/env python3
"""Packt app/ui/index.html als src/webui.h in die Firmware, damit die App auch im Browser läuft."""
import gzip
from pathlib import Path
root = Path(__file__).parent.parent
data = gzip.compress((root / "app/ui/index.html").read_bytes(), 9, mtime=0)
lines = [",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)]
(root / "src/webui.h").write_text(f"// Automatisch erzeugt von tools/make_webui.py\n#pragma once\n#include <cstdint>\nstatic const uint8_t webui[{len(data)}] = {{\n" + "\n".join(lines) + "\n};\n")
print(len(data), "Byte")
