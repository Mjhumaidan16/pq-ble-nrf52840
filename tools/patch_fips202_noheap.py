"""Make PQClean's fips202 heap-free: keep the Keccak state inside the ctx struct.

PQClean allocates every SHAKE/SHA3 context with malloc(). This rewrites
  typedef struct { uint64_t *ctx; } X;   ->  typedef struct { uint64_t ctx[26]; } X;
and removes the malloc/NULL-check/free lines. Behaviour is otherwise unchanged.

usage: python -I patch_fips202_noheap.py <fips202.h> <fips202.c>
"""
import re
import sys

h, c = sys.argv[1], sys.argv[2]

hs = open(h, encoding="utf-8").read()
n_h = hs.count("uint64_t *ctx;")
hs = hs.replace("uint64_t *ctx;", "uint64_t ctx[26]; /* pqble: inline state, no heap */")
open(h, "w", encoding="utf-8", newline="\n").write(hs)

cs = open(c, encoding="utf-8").read()
alloc = re.compile(
    r"[ \t]*(\w+)->ctx = malloc\([A-Z_]+\);\n[ \t]*if \(\1->ctx == NULL\) \{\n[ \t]*exit\(111\);\n[ \t]*\}\n")
cs, n_alloc = alloc.subn("", cs)
cs, n_free = re.subn(r"free\((\w+)->ctx\);", r"(void)\1; /* pqble: no heap */", cs)
open(c, "w", encoding="utf-8", newline="\n").write(cs)

left = len(re.findall(r"\bmalloc\(|\bfree\(", cs))
print(f"header ctx fields: {n_h}, malloc blocks removed: {n_alloc}, free calls removed: {n_free}, remaining: {left}")
if left:
    sys.exit("malloc/free still present")
