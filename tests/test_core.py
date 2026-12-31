"""Run with python3 tests/test_core.py in WSL. Only a temporary clone is writable."""
import ctypes
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

WORK = Path(__file__).resolve().parents[1]
ZIP = Path(os.environ["XEFU_PACK"]).resolve()
ZIP_SHA = "79d77975d1c70d473be76578c516edf000e0b38d3fe09714b626471d2ccccda2"
PREFIX = "Hacked_Xefu_Pack/Compatibility/"
DIR = b"Compatibility"
C = Path(DIR.decode())
CORES = Path("Cores")
SLOTS = [f"xefu{x}.xex" for x in ("", "2", "3", "5", "1_1", "6", "7", "7b")]
TITLES = [f"xefutitle{x}.xex" for x in ("5", "6", "7", "7b", "")]
LOADER = "config_loader_xefu7.xex"
FORCED = {
    2: (LOADER, "7"), 3: ("xefu2021c.xex", "2021"),
    4: ("xefu2021b.xex", "2021"), 5: ("xefu2021a.xex", "2021"),
    6: ("xefu2019.xex", "2019"), 7: ("xefu7b.xex", "7b"),
    8: ("xefu7.xex", "7"), 9: ("xefu6.xex", "6"),
    10: ("xefu5.xex", "5"), 11: ("xefu3.xex", None),
    12: ("xefu2.xex", None), 13: ("xefu1_1.xex", None),
    14: ("xefu.xex", None),
}


def build():
    # Keep production sources untouched, including #include <openssl/sha.h>.
    # Debian runtime includes libcrypto but may lack the development headers.
    if not Path("/usr/include/openssl/sha.h").exists():
        Path("openssl").mkdir()
        Path("openssl/sha.h").write_text(
            "#include <stddef.h>\n"
            "unsigned char *SHA256(const unsigned char *, size_t, unsigned char *);\n"
        )
    Path("simulate.c").write_text("int simulate_interrupt=0;\n")
    subprocess.run([
        "cc", "-std=gnu17", "-Wall", "-Wextra", "-Werror", "-O2",
        "-fPIC", "-shared", "-Wl,-z,defs", "-DXE_HOST", "-I.",
        "-I"+str(WORK / "xe-build"), str(WORK / "src/core.c"), "simulate.c", "-l:libcrypto.so.3",
        "-o", "core.so"
    ], check=True)
    lib = ctypes.CDLL("./core.so")
    lib.core_check.argtypes = [ctypes.c_char_p]
    lib.core_set.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.core_name.argtypes = [ctypes.c_int]
    lib.core_name.restype = ctypes.c_char_p
    print("Compiled XE_HOST, libcrypto.so.3, source SHA-256", sha(WORK / "src/core.c"))
    return lib


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def tree(folder):
    return {str(p.relative_to(folder)): sha(p) if p.is_file() else None
            for p in folder.rglob("*")}


def changed(a, b):
    return sorted(k for k in a.keys() | b.keys()
                  if k not in a or k not in b or a[k] != b[k])


def expected(original, idx):
    result = original.copy()
    if idx == 0:
        result["xefu7.xex"] = original[LOADER]
    elif idx in FORCED:
        core, table = FORCED[idx]
        result.update(dict.fromkeys(SLOTS, original[core]))
        if table:
            result.update(dict.fromkeys(TITLES, original[f"xefutitle{table}.xex"]))
    return result


def verify(folder, want):
    diff = changed(want, tree(folder))
    assert not diff, (folder, diff)


def run():
    lib = build()
    interrupt = ctypes.c_int.in_dll(lib, "simulate_interrupt")
    assert sha(ZIP) == ZIP_SHA
    with zipfile.ZipFile(ZIP) as z:
        for n in z.namelist():
            if not n.startswith(PREFIX) or n.endswith("/"):
                continue
            rel = Path(n[len(PREFIX):])
            assert not rel.is_absolute() and ".." not in rel.parts
            p = C / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(z.read(n))
    orig = tree(C)
    assert sum(v is not None for v in orig.values()) == 180
    shutil.copyfile(C / LOADER, C / "xefu7.xex")
    CORES.mkdir()
    for i in range(20):
        name = f"{i:02d}.bin"
        shutil.copyfile(WORK / "xe-dist/Cores" / name, CORES / name)
    binaries = tree(CORES)
    assert sorted(binaries.values()) == sorted(
        v for k, v in orig.items() if "/" not in k and k.endswith(".xex"))
    print("Verified 180 original files and 20 exact core binaries")

    def switch(idx):
        assert lib.core_set(DIR, idx) == 0, idx
        verify(C, expected(orig, idx))
        assert lib.core_check(DIR) == idx, idx
        verify(CORES, binaries)
        print("PASS", idx, lib.core_name(idx).decode())

    start = expected(orig, 0)
    assert lib.core_check(DIR) == 0
    for idx in [*range(15), 0]:
        switch(idx)
    verify(C, start)

    def rollback(source, to, after):
        before = expected(orig, source)
        verify(C, before)
        interrupt.value = after
        assert lib.core_set(DIR, to) == -2
        interim = tree(C)
        assert "xfmgr.tx" in interim
        diff = changed(before, interim)
        assert len(diff) == after + 1 and set(diff) <= set(SLOTS + TITLES + ["xfmgr.tx"]), diff
        assert lib.core_check(DIR) == source
        verify(C, before)
        verify(CORES, binaries)
        print(f"PASS rollback {source}->{to} after {after} writes, restored {source}")

    rollback(0, 3, 2)
    rollback(0, 3, 13)
    switch(3)
    rollback(3, 0, 13)
    switch(0)
    for idx in (-1, 15):
        assert lib.core_set(DIR, idx) == -1
        verify(C, start)
    print("PASS out-of-range profiles")
    for path in (C / "xefu7.xex", C / "xbox.xex", C / "xfmgr.tx", CORES / "11.bin"):
        previous = path.read_bytes() if path.exists() else None
        path.write_bytes(b"unrecognized")
        before, bins = tree(C), tree(CORES)
        assert lib.core_set(DIR, 3) == -1, path
        verify(C, before)
        verify(CORES, bins)
        if previous is None:
            path.unlink()
        else:
            path.write_bytes(previous)
        print("PASS refused to overwrite unknown data", path)
    verify(C, start)
    verify(CORES, binaries)
    print("All checks passed, exact initial state restored")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Tests require Python assertions")
    with tempfile.TemporaryDirectory(prefix="xe-core-", dir="/tmp") as tmp:
        cwd = Path.cwd()
        try:
            os.chdir(tmp)
            run()
        finally:
            os.chdir(cwd)
