#!/usr/bin/env python3
"""Converts an mwcc -MD depfile (Windows paths, as seen through wibo/wine) to POSIX paths for ninja."""
import re
import sys
from pathlib import Path


def transform(src, dst):
    out = []
    for line in Path(src).read_text(errors="replace").splitlines():
        cont = line.rstrip().endswith(" \\")
        body = line.rstrip()[:-2] if cont else line.rstrip()
        body = re.sub(r"\b[A-Za-z]:\\", "/", body).replace("\\", "/")
        out.append(body + (" \\" if cont else ""))
    Path(dst).write_text("\n".join(out) + "\n")


if __name__ == "__main__":
    transform(sys.argv[1], sys.argv[2])
