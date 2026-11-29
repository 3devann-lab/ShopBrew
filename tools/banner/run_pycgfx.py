#!/usr/bin/env python3
"""Runs pycgfx's converter on Python < 3.12 (it uses itertools.batched)."""
import itertools
import os
import runpy
import sys

if not hasattr(itertools, "batched"):
    def batched(iterable, n):
        it = iter(iterable)
        while True:
            chunk = tuple(itertools.islice(it, n))
            if not chunk:
                return
            yield chunk
    itertools.batched = batched

pycgfx = os.environ.get("PYCGFX_DIR") or sys.exit("PYCGFX_DIR not set")
sys.path.insert(0, pycgfx)
sys.argv = [os.path.join(pycgfx, "main.py")] + sys.argv[1:]
runpy.run_path(sys.argv[0], run_name="__main__")
