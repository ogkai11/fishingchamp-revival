#!/usr/bin/env python3
"""protocol.catalog_drift: is data/protocol/messages.json still the same as report 03's catalog?

The repo keeps a snapshot of SH\\reports\\messages.json (our RE output). When report 03 is
updated, this test notices. It is a WARNING, not a failure: it exits 77, which CTest reports as
"Skipped" with the reason in the output. Set FC_PROTOCOL_DRIFT_STRICT=1 to make drift fail.
To update: copy the new file to data/protocol/messages.json, rebuild (the generator re-runs and
validates it against layout_overrides.json) and run `ctest -L protocol`.

Exit codes: 0 identical, 77 drift or shared folder missing (warning), 1 drift in strict mode.
"""
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SNAPSHOT = ROOT / "data" / "protocol" / "messages.json"
SKIP = 77


def shared_catalog() -> Path:
    sh = os.environ.get("FC_SH_DIR") or os.path.join(os.environ.get("LOCALAPPDATA", ""), "Temp",
                                                     "fishingchamp_rewrite")
    return Path(sh) / "reports" / "messages.json"


def summarize(a, b):
    """Plain-language list of what changed between two catalogs."""
    out = []
    ma = {m["opcode"]: m for m in a.get("messages", [])}
    mb = {m["opcode"]: m for m in b.get("messages", [])}
    for op in sorted(set(ma) | set(mb)):
        if op not in mb:
            out.append(f"  0x{op:04X} {ma[op]['name']}: removed in the report")
        elif op not in ma:
            out.append(f"  0x{op:04X} {mb[op]['name']}: new in the report")
        elif ma[op] != mb[op]:
            keys = sorted(k for k in set(ma[op]) | set(mb[op]) if ma[op].get(k) != mb[op].get(k))
            out.append(f"  0x{op:04X} {ma[op]['name']}: changed {', '.join(keys)}")
    for k in sorted(set(a) | set(b)):
        if k != "messages" and a.get(k) != b.get(k):
            out.append(f"  top-level '{k}' changed")
    return out


def main():
    strict = os.environ.get("FC_PROTOCOL_DRIFT_STRICT") == "1"
    src = shared_catalog()
    if not src.exists():
        print(f"WARNING: {src} not found; cannot check the snapshot for drift.")
        return SKIP
    a = json.loads(SNAPSHOT.read_text(encoding="utf-8"))
    b = json.loads(src.read_text(encoding="utf-8"))
    if a == b:
        print(f"catalog_drift: {SNAPSHOT.relative_to(ROOT)} matches {src} "
              f"({len(a['messages'])} messages): OK")
        return 0
    print(f"WARNING: data/protocol/messages.json differs from {src}:")
    print("\n".join(summarize(a, b)[:50]))
    print("Update: copy the report's file over the snapshot, rebuild, run ctest -L protocol.")
    return 1 if strict else SKIP


if __name__ == "__main__":
    sys.exit(main())
