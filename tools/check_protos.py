#!/usr/bin/env python3
"""Lists calls in src/ and libs/ to functions with no declaration in scope.

The build compiles with -w off, and the compiler then accepts a call to an undeclared function without a word
(an implicit int declaration). That hides a missing #include whenever a declaration moves to its own file's
header. The build compiles each src/ and libs/ file with -w on -requireprotos first: when that compile passes,
its object is the build's object (the flags change only the messages, no object byte) and the file has no finding.
Otherwise the file is compiled as usual, then once more with -requireprotos, which writes what it finds to
build/<ver>/protos/<path>.txt. `ninja protos` builds those files; ninja reruns a file only when it or a header it
includes changes. This runs that target and prints the results.

  check_protos.py                          run `ninja protos` and list every call without a declaration
  check_protos.py --build OUT DEP OBJ -- CMD...
                                           (used by the build) run the build's compile CMD (-w off), write the
                                           findings of its -requireprotos check to OUT, then in this process
                                           transform_dep.py DEP, demote_multidef.py OBJ and mark_data.py OBJ
  check_protos.py --one OUT DEP -- CMD...  run one -requireprotos compile, write its findings to OUT and its ninja
                                           depfile to DEP
"""
import os
import re
import subprocess
import sys
from pathlib import Path

from transform_dep import transform

ROOT = Path(__file__).resolve().parent.parent


def one(out, dep, cmd):
    run = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    log = run.stdout + run.stderr
    lines = []
    for m in re.finditer(r"^(\S+?):(\d+): function has no prototype", log, re.M):
        line = (ROOT / m[1].replace("\\", "/")).read_text().split("\n")[int(m[2]) - 1].strip()
        lines.append(f"{m[1]}:{m[2]}: no declaration in scope: {line}\n")
    if run.returncode and not lines:
        # Some other error: fail the edge so it isn't recorded as clean.
        sys.stderr.write(log)
        sys.exit(run.returncode)
    if run.returncode:
        # A failed compile writes no depfile; compile once more without -requireprotos to get one, so a fix in a
        # header still reruns this file.
        plain = [a for a in cmd if a != "-requireprotos"]
        plain[plain.index("-w") + 1] = "off"
        subprocess.run(plain, cwd=ROOT, capture_output=True, check=True)
    transform(dep, dep)
    Path(out).write_text("".join(lines))


def requireprotos(cmd):
    """CMD with its -w off turned into -w on -requireprotos (unchanged without a -w off)."""
    for i in range(len(cmd) - 1):
        if cmd[i:i + 2] == ["-w", "off"]:
            return cmd[:i] + ["-w", "on", "-requireprotos"] + cmd[i + 2:]
    return list(cmd)


def build_one(out, cmd):
    """The build's compile CMD and the findings in OUT: one compile when the -requireprotos compile passes."""
    if subprocess.run(requireprotos(cmd), cwd=ROOT, capture_output=True).returncode == 0:
        Path(out).write_text("")
        return
    # Something to report (a call without a declaration, an intrinsic, an error): the build's own compile with its
    # messages as they are, then the check as its own compile into build/<ver>/protos/. tools/protos_prefix.h
    # declares the compiler intrinsics; -prefix looks it up from the first include directory.
    run = subprocess.run(cmd, cwd=ROOT)
    if run.returncode:
        sys.exit(run.returncode)
    base = Path(out).with_suffix("")
    check = requireprotos(cmd)
    at = check.index("-d")
    check[at:at] = ["-prefix", f"{os.pardir}/tools/protos_prefix.h"]
    check[check.index("-o") + 1] = str(base.parent)
    one(out, f"{base}.d", check)


def main():
    if sys.argv[1:2] == ["--build"]:
        from demote_multidef import demote
        from mark_data import mark
        out, dep, obj = sys.argv[2:5]
        build_one(out, sys.argv[6:])
        transform(dep, dep)
        demote(Path(obj))
        mark(Path(obj))
        return
    if sys.argv[1:2] == ["--one"]:
        return one(sys.argv[2], sys.argv[3], sys.argv[5:])
    build = subprocess.run(["ninja", "protos"], cwd=ROOT, capture_output=True, text=True)
    if build.returncode:
        sys.exit(build.stdout + build.stderr)
    query = subprocess.run(["ninja", "-t", "query", "protos"], cwd=ROOT, capture_output=True, text=True).stdout
    found = 0
    for path in re.findall(r"^\s{4}(\S+\.txt)$", query, re.M):
        text = (ROOT / path).read_text()
        sys.stdout.write(text)
        found += text.count("\n")
    print(f"{found} call(s) without a declaration", file=sys.stderr)
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
