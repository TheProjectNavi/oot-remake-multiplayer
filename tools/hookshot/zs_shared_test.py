"""patches-v4 0026 (design-longshot4-p4 2.9 P-C, v3 0073 re-based): host/zs.c's shared cache writes. Run on Longshot
v4's source with our patches-v4 applied:
    python -I -B zs_shared_test.py <patched source> [--cc gcc]
host/zs.c is compiled as is (its zstd and RomFS readers stubbed: only the writers are run). Checked: hos_zs_write writes a
zstd frame of raw blocks through a stand-in of this process's own name ("<path>.<pid>.new") and leaves none; on Windows,
with the target held open by a reader that lets nobody replace it (another game serving the file), hos_zs_write gives 0,
leaves the target as it was and no stand-in, and hos_zs_write_shared gives 2, changes the path to this game's own copy
(the stand-in, a whole frame) and leaves the target as it was; a path with no room for the stand-in's name is refused.
Exit status 0 when all hold.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

TEST = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

int hos_zs_write(const char *path, const uint8_t *data, size_t n);
int hos_zs_write_shared(char *path, size_t cap, const uint8_t *data, size_t n);

static long size_of(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fclose(f);
    return n;
}
static int frame_ok(const char *p, size_t n) {   /* (10-byte head, then raw blocks of at most 128 KB, 3 bytes each) */
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    uint8_t h[10];
    const int ok = fread(h, 1, 10, f) == 10 && h[0] == 0x28 && h[1] == 0xB5 && h[2] == 0x2F && h[3] == 0xFD &&
                   (uint32_t)(h[6] | h[7] << 8 | h[8] << 16 | (uint32_t)h[9] << 24) == n;
    fclose(f);
    const size_t blocks = n ? (n + 131071) / 131072 : 1;
    return ok && size_of(p) == (long)(10 + n + 3 * blocks);
}
static unsigned long pid(void) {
#ifdef _WIN32
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

int main(int argc, char **argv) {
    assert(argc == 2);
    char path[4096], stand_in[4200];
    snprintf(path, sizeof path, "%s/rsizetable.zs", argv[1]);
    snprintf(stand_in, sizeof stand_in, "%s.%lu.new", path, pid());
    const size_t n = 300000;
    uint8_t *data = (uint8_t *)malloc(n);
    for (size_t i = 0; i < n; i++) data[i] = (uint8_t)(i * 7);
    /* (written whole through this process's own stand-in, none left) */
    assert(hos_zs_write(path, data, n) == 1);
    assert(frame_ok(path, n) && size_of(stand_in) == -1);
    /* (shared, nothing holds it: the path itself) */
    char shared[4096];
    snprintf(shared, sizeof shared, "%s", path);
    assert(hos_zs_write_shared(shared, sizeof shared, data, 1000) == 1 && !strcmp(shared, path) && frame_ok(path, 1000));
    assert(size_of(stand_in) == -1);
    /* (a path with no room for ".<pid>.new" is refused, never cut) */
    char long_path[5000];
    memset(long_path, 'a', sizeof long_path - 1);
    long_path[sizeof long_path - 1] = 0;
    assert(hos_zs_write(long_path, data, 10) == 0);
#ifdef _WIN32
    /* (another game serves the file: open with read share only, so a move onto it is refused) */
    HANDLE held = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    assert(held != INVALID_HANDLE_VALUE);
    assert(hos_zs_write(path, data, n) == 0);
    assert(frame_ok(path, 1000) && size_of(stand_in) == -1);
    snprintf(shared, sizeof shared, "%s", path);
    assert(hos_zs_write_shared(shared, sizeof shared, data, n) == 2);
    assert(!strcmp(shared, stand_in) && frame_ok(stand_in, n) && frame_ok(path, 1000));
    /* (no room in the caller's buffer for the copy's name: nothing kept, 0) */
    char small[4096];
    snprintf(small, strlen(path) + 1, "%s", path);
    assert(hos_zs_write_shared(small, strlen(path) + 1, data, 10) == 0 && !strcmp(small, path) && frame_ok(path, 1000));
    CloseHandle(held);
#endif
    free(data);
    puts("ok");
    return 0;
}
'''

LINUX_SHIMS = r'''
#include <stdio.h>
#include <unistd.h>
int MoveFileExA(const char *from, const char *to, unsigned flags) { (void)flags; return rename(from, to) == 0; }
void Sleep(unsigned ms) { usleep(ms * 1000u); }
'''


def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode != 0:
        sys.exit(f"FAIL: {' '.join(map(str, cmd))}\n{r.stdout}{r.stderr}")
    return r.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source", type=Path)
    ap.add_argument("--cc", default="gcc")
    a = ap.parse_args()
    src = a.source.resolve()
    zs = src / "host" / "zs.c"
    if "hos_zs_write_shared" not in zs.read_text(encoding="utf-8"):
        sys.exit("FAIL: host/zs.c has no hos_zs_write_shared (patches-v4 0026 not applied)")
    inc = ["-I", str(src / "host"), "-I", str(src / "third_party" / "zstd" / "lib"), "-I", str(src / "builder" / "rt")]
    if os.name != "nt":
        # (as Longshot's own Linux build compiles host/*.c: builder/crates/build-compile/src/plan.rs plan_host)
        inc = ["-I", str(src / "host" / "posix"), "-D_GNU_SOURCE", *inc, "-mcx16", "-DA64_RUNTIME"]
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        obj = t / "zs.o"
        # (-Werror on Windows, the game's own target; on Linux through host/posix's windows.h, warnings are not ours)
        warn = ["-Wall", "-Wextra", "-Werror"] if os.name == "nt" else ["-w"]
        run([a.cc, "-std=gnu11", *warn, "-c", str(zs), *inc, "-o", str(obj)])
        undefined = run(["nm", "-u", str(obj)]).split()
        # (the readers' zstd and RomFS calls, and on Linux host/posix's Win32 calls the writers do not use: stubs)
        own = {"MoveFileExA", "Sleep"} if os.name != "nt" else set()
        pattern = r"_?(ZSTD_\w+|hos_romfs_\w+)" if os.name == "nt" else r"_?(ZSTD_\w+|hos_romfs_\w+|[A-Z]\w*)"
        stubs = sorted({s.lstrip("_") for s in undefined if re.fullmatch(pattern, s)} - own)
        stub_c = "".join(f"int {s}(void) {{ return 0; }}\n" for s in stubs)
        stub_c += "#include <stdarg.h>\n#include <stdio.h>\n"
        stub_c += "void hos_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(\"\"); }\n"
        if os.name != "nt":
            stub_c += "#include <stdint.h>\n" + LINUX_SHIMS
        (t / "stubs.c").write_text(stub_c, encoding="utf-8")
        (t / "test.c").write_text(TEST, encoding="utf-8")
        exe = t / ("t.exe" if os.name == "nt" else "t")
        run([a.cc, "-std=gnu11", str(t / "test.c"), str(t / "stubs.c"), str(obj), "-o", str(exe)])
        work = t / "cache"
        work.mkdir()
        out = run([str(exe), str(work)])
        if "ok" not in out:
            sys.exit("FAIL: " + out)
    print("zs_shared_test: ok")


if __name__ == "__main__":
    main()
