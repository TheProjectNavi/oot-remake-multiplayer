"""Patch 0061 (row 379; on v4 patches-v4 0036, which also runs the cases on GpuWriteHistoryBTree), a picture flashing at the pause menu's opening): a GPU write whose write-back is left out (over
RX_VK_WB_MAX_KB) is still written back to guest memory where it lies over a texture the GPU drew. Run on Longshot's
source with our patches applied (the linux-longshot job: the kit's data/builder/source after build.sh --renderer-only):
    python -I -B drawn_writeback_test.py <patched source> [--cxx g++]
The tests are ours (adapted from Longshot's tests/, GPL-3.0 as this repo): the Linux AppImage ships no tests/.
  1. drawn_writeback/drawn_parts_cases.cpp: gpu/vk/gpu_write_history.h's record() reports the parts of a write over live
     images the GPU drew, and only those.
  2. drawn_writeback/direct_buffer_writes_cases.cpp: gpu_buffer_bind and its helpers, cut out of gpu/vk/vk_memory.cpp, with
     authored pools: a left-out binding writes back only the parts over drawn textures (clipped to the binding, also at a
     virtual GPU address) and counts them for the log; one with no drawn texture stays left out; every older case holds.
  3. The source: texture_gpu_wrote passes its drawn list to record(); gpu_buffer_bind asks for it before anything else and
     writes the drawn parts back inside the leave-out branch, after the kept ranges.
Exit status 0 when all hold.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent / "drawn_writeback"
CASES = ("left_out", "left_out_drawn", "left_out_drawn_virtual", "mirror_off", "upload_off", "refused", "virtual_write",
         "large_write", "no_recording", "readonly", "mirror_pending", "mirror_on", "invalid_pool", "invalid_mapping")


def block(source, signature, semicolon=False):
    start = source.index(signature)
    at = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[at] == "{") - (source[at] == "}")
        at += 1
    if semicolon:
        assert source[at] == ";", signature
        at += 1
    return source[start:at]


def run(command, cwd, timeout=120):
    r = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    return r.returncode, (r.stdout + r.stderr).strip()


def check_source(src):
    """3. The order in the source the cut-out test cannot see."""
    tex = (src / "gpu/vk/vk_texture.cpp").read_text(encoding="utf-8")
    wrote = block(tex, "void texture_gpu_wrote(uint64_t gpu, uint64_t size, std::vector<std::pair<uint64_t, uint64_t>>* drawn) {")
    if "gpu_wrote.record(lo, hi, rec_value, 0, drawn, frame_no);" not in wrote:
        return "texture_gpu_wrote does not pass its drawn list and the present to GpuWriteHistory::record"
    for need, why in (("gpu_wrote.drew(tex->id, tex->gpu, end, rec_value, 0, frame_no);", "drew() is not given the present"),
                      ("gpu_wrote.written_parts(", "the texture check does not ask for the parts written over a drawn image"),
                      ("gpu_wrote.uploaded_parts(", "an upload does not drop the parts it took (kMaxParts reached: a whole upload)"),
                      ("tl_drawn_exact = drawn_partial;", "the upload of a drawn image's parts is not exact"),
                      ("if (!tl_drawn_exact && !coop_over && !(tex.gpu < (1ull << 40)",
                       "the GPU unswizzle (whole levels) is not skipped for a drawn image's parts"),
                      ("drawn_parts::blocks(*dirty, src_off, row_bytes, nrows,", "the CPU route does not copy only the written GOB blocks"),
                      ("tex->gpu_written = drawn_partial && was_drawn;", "a partial upload drops the image's drawn state")):
        if need not in tex:
            return why
    if is_v4(src):   # (v4, patches-v4 0036: the B-tree history, v4's default, too)
        for need, why in (("gpu_wrote_btree.record(lo, hi, rec_value, 0, mode == 1 ? drawn : nullptr, frame_no);",
                           "texture_gpu_wrote does not pass its drawn list to the B-tree history in mode 1"),
                          ("gpu_wrote_btree.drew(tex->id, tex->gpu, end, rec_value, 0, frame_no);",
                           "the B-tree's drew() is not given the present"),
                          ("gpu_wrote_btree.written_parts(", "the texture check does not ask the B-tree for the parts"),
                          ("gpu_wrote_btree.uploaded_parts(", "an upload does not drop the parts it took from the B-tree")):
            if need not in tex:
                return why
    mem = (src / "gpu/vk/vk_memory.cpp").read_text(encoding="utf-8")
    bind = block(mem, "BufferRef gpu_buffer_bind(")
    top = bind.index("if (written) texture_gpu_wrote(gpu, size, &drawn);") if "if (written) texture_gpu_wrote(gpu, size, &drawn);" in bind else -1
    if top < 0 or bind.index("drawn.clear();") > top:
        return "gpu_buffer_bind does not clear and fill its drawn list first (texture_gpu_wrote(gpu, size, &drawn))"
    m = re.search(r"if \(!wb_leave_out\(wlo, whi, keep\)\)[^\n]*\n\s*else \{", bind)
    if not m:
        return "gpu_buffer_bind has no leave-out branch (wb_leave_out(wlo, whi, keep) ... else {)"
    branch = block(bind[m.end() - 6:], "else {")
    keep_at = branch.find("for (const auto& [klo, khi] : keep)")
    drawn_at = branch.find("for (const auto& [dlo, dhi] : drawn)")
    if keep_at < 0 or drawn_at < keep_at:
        return "the leave-out branch does not write back the drawn parts after the kept ranges"
    if "writebacks.push_back({p, glo - p->lo, ghi - p->lo});" not in branch:
        return "the leave-out branch's drawn loop queues no write-back"
    if "write-backs left out (600 submits)" not in mem or "written back all the same over textures the GPU drew" not in mem:
        return "the write-backs left out line does not count the drawn parts"
    return ""


def is_v4(src):
    """v4 with patches-v4 0036: the B-tree history (tex_btree_get_fast.h) has the drawn parts too"""
    bt = src / "gpu/vk/tex_btree_get_fast.h"
    return bt.is_file() and "written_parts(" in bt.read_text(encoding="utf-8")


def cut_out(src):
    """2's sources, as Longshot's tests/test_direct_buffer_writes.py cuts them."""
    source = (src / "gpu/vk/vk_memory.cpp").read_text(encoding="utf-8")
    header = (src / "gpu/vk/vk_internal.h").read_text(encoding="utf-8")
    declarations = "\n".join(re.findall(r"^constexpr uint64_t [^;\n]+;", source, re.M))
    dimensions = []
    for name in ("kPageShift", "kChunkPages", "kPages"):
        value = re.search(r"\b" + name + r"\s*=\s*([^,;]+)[,;]", declarations)
        assert value, "missing page-table dimension: " + name
        dimensions.append("constexpr uint64_t %s = %s;" % (name, value[1]))
    types = "\n".join(dimensions) + "\n\n" + "\n\n".join([block(header, "struct BufferRef {", True), block(source, "struct Pool {", True),
                                                          block(source, "struct TlPool {", True), block(source, "struct WriteBack {", True)])
    pages = source[source.index("std::mutex wb_pages_mu;"):source.index("void wb_pages_note(")]
    direct_note = block(source, "void note_direct_write(") if "void note_direct_write(" in source else ""
    marks = '#include "%s"\nusing mkwvk::PageMarks;' % (src / "gpu/vk/page_marks.h").as_posix()
    actual = "\n\n".join([marks, pages, block(source, "void wb_pages_note("), block(source, "uint64_t memory_writeback_value("),
        block(source, "uint64_t gpu_bind_stamp("), block(source, "uint32_t bind_slot("), block(source, "bool bind_memo_hit("),
        block(source, "struct BindMemo {", True), "thread_local BindMemo bind_memo[256];", direct_note,
        block(source, "void shadow_forget(Pool& p, uint64_t at, uint64_t len) {"),
        '#include "%s"' % (src / "gpu/vk/sparse_mirror.h").as_posix(),
        block(source, "uint64_t sparse_block("), block(source, "bool block_has("), block(source, "bool sparse_has("),
        "std::vector<Pool*> sparse_wanted;\nint64_t st_sparse_in_place = 0, st_sparse_mixed = 0, st_sparse_past = 0;",
        block(source, "struct GuestPool {", True), "std::vector<GuestPool> guest_pools;",
        block(source, "bool sparse_none("), block(source, "bool sparse_gaps_outside_pools("), block(source, "void sparse_touch("),
        block(source, "void sparse_want("),
        block(source, "BufferRef gpu_buffer_bind(")])
    return types, actual


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source")
    ap.add_argument("--cxx", default=os.environ.get("CXX", "g++"))
    a = ap.parse_args()
    src = Path(a.source).resolve()
    cxx = shutil.which(a.cxx)
    if not cxx:
        print("FAIL: C++ compiler not found: %s" % a.cxx)
        return 1
    if not (src / "gpu/vk/gpu_write_history.h").is_file():
        print("FAIL: %s has no gpu/vk/gpu_write_history.h" % src)
        return 1
    if "std::vector<std::pair<uint64_t, uint64_t>>* drawn" not in (src / "gpu/vk/gpu_write_history.h").read_text(encoding="utf-8"):
        print("FAIL: %s: GpuWriteHistory::record takes no drawn list (patch 0061 not applied)" % src)
        return 1
    failed = 0
    why = check_source(src)
    print("FAIL source: " + why if why else "PASS source order")
    failed += bool(why)
    flags = ["-std=c++20", "-O0", "-Wall", "-Wextra", "-Werror", "-D_CRT_SECURE_NO_WARNINGS"]
    with tempfile.TemporaryDirectory(prefix="drawn-writeback-") as folder:
        tmp = Path(folder)
        exe = tmp / "drawn_parts"
        code, out = run([cxx] + flags + ["-I" + str(src / "gpu/vk"), str(HERE / "drawn_parts_cases.cpp"), "-o", str(exe)], tmp)
        if code:
            print(out)
            print("FAIL: drawn_parts_cases.cpp does not compile")
            return 1
        code, out = run([str(exe)], tmp, 10)
        print(out)
        failed += code != 0
        if is_v4(src):   # (v4: the same cases on GpuWriteHistoryBTree, patches-v4 0036)
            exe = tmp / "drawn_parts_btree"
            code, out = run([cxx] + flags + ["-DDRAWN_HISTORY_BTREE", "-I" + str(src / "gpu/vk"),
                                             str(HERE / "drawn_parts_cases.cpp"), "-o", str(exe)], tmp)
            if code:
                print(out)
                print("FAIL: drawn_parts_cases.cpp does not compile on GpuWriteHistoryBTree (patches-v4 0036 not applied?)")
                return 1
            code, out = run([str(exe)], tmp, 10)
            print(out)
            failed += code != 0
        if is_v4(src):
            # (v4: gpu_buffer_bind calls v4-only helpers (read spans, span memo) the v3 cut-out does not carry; 0061's
            # vk_memory.cpp hunks apply to v4 unchanged and check 3 above holds their order. Not compiled here on v4.)
            print("SKIP direct-write cases on v4 (the cut-out is v3's; source order checked above)")
            if failed:
                print("FAIL: patch 0061's tests: %d failed" % failed)
                return 1
            print("ok: patch 0061 / patches-v4 0036 tests on %s (source order, drawn parts on both histories)" % src)
            return 0
        types, actual = cut_out(src)
        (tmp / "direct_write_types.inc").write_text(types + "\n", encoding="utf-8")
        (tmp / "direct_write_actual.inc").write_text(actual + "\n", encoding="utf-8")
        exe = tmp / "direct_writes"
        env_on = src / "gpu/vk/compat/longshot_env.h"
        code, out = run([cxx] + flags + ["-include", str(env_on), "-I" + str(tmp), str(HERE / "direct_buffer_writes_cases.cpp"),
                                         "-o", str(exe)], tmp)
        if code:
            print(out)
            print("FAIL: direct_buffer_writes_cases.cpp does not compile against the patched gpu_buffer_bind")
            return 1
        for case in CASES:
            code, out = run([str(exe), case], tmp, 10)
            print(out)
            failed += code != 0
    if failed:
        print("FAIL: patch 0061's tests: %d failed" % failed)
        return 1
    print("ok: patch 0061's tests on %s (source order, drawn parts, %d direct-write cases)" % (src, len(CASES)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
