#!/usr/bin/env python3
"""Check that a Log.txt contains every given line text.

    python -I tools/check_log.py out/profiles/p0/Log.txt "Application Start!" "Screenshot:"
    python -I tools/check_log.py --in-order Log.txt "Begin StateGameStart OK!" "End StateGameStart OK!"

A text matches when some log line starts with it. With --in-order the texts must also
appear in the given order (each one after the line that matched the previous text).
Exit 0 when all are found, 1 otherwise, 2 when the file is missing.
"""
import sys
from pathlib import Path


def main() -> int:
    args = sys.argv[1:]
    in_order = bool(args) and args[0] == "--in-order"
    if in_order:
        args = args[1:]
    if len(args) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    path = Path(args[0])
    if not path.is_file():
        print(f"check_log: file not found: {path}", file=sys.stderr)
        return 2
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    texts = args[1:]
    if not in_order:
        missing = [t for t in texts if not any(line.startswith(t) for line in lines)]
        for t in texts:
            print(f"check_log: {'MISSING' if t in missing else 'found  '} {t!r}")
        return 1 if missing else 0
    pos = 0
    ok = True
    for t in texts:
        hit = next((i for i in range(pos, len(lines)) if lines[i].startswith(t)), None)
        if hit is None:
            print(f"check_log: MISSING (in order, after line {pos}) {t!r}")
            ok = False
        else:
            print(f"check_log: found   line {hit + 1:4d} {t!r}")
            pos = hit + 1
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
