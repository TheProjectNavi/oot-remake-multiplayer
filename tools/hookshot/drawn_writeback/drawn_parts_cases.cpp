// Patch 0061 (row 379): GpuWriteHistory::record reports the parts of a write over live images the GPU drew. The case is
// Longshot's tests/test_wrote_regions.cpp's (GPL-3.0, as this repo) drawn-parts block; tools/hookshot/drawn_writeback_test.py
// compiles it with -I <patched source>/gpu/vk (the Linux AppImage ships no tests/).
#include "gpu_write_history.h"
#include "drawn_parts.h"
// (v4, patches-v4 0036) -DDRAWN_HISTORY_BTREE: the same cases on GpuWriteHistoryBTree (tex_btree_get_fast.h), the history
// v4 runs by default (RX_VK_TEX_BTREE_GET_FAST unset = mode 1), and the parts kept across its bridge to the legacy one
#ifdef DRAWN_HISTORY_BTREE
#include "tex_btree_get_fast.h"
using History = mkwvk::GpuWriteHistoryBTree;
#define HISTORY_NAME "GpuWriteHistoryBTree"
#else
using History = mkwvk::GpuWriteHistory;
#define HISTORY_NAME "GpuWriteHistory"
#endif

#include <cstdio>
#include <utility>
#include <vector>

#define CHECK(c)                                                                     \
    do {                                                                             \
        if (!(c)) {                                                                  \
            std::fprintf(stderr, "%s:%d: not true: %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                                \
        }                                                                            \
    } while (0)

int main() {
    // A write reports the part of it over each live image the GPU drew, and only those: an image only made (never
    // drawn), a forgotten one and the bytes outside every image are not reported
    History drawn_parts;
    std::vector<std::pair<uint64_t, uint64_t>> drawn;
    drawn_parts.watch(1, 0x1000, 0x3000);   // drawn below
    drawn_parts.watch(2, 0x5000, 0x6000);   // only made
    drawn_parts.watch(3, 0x8000, 0x9000);   // drawn, then forgotten
    drawn_parts.drew(1, 0x1000, 0x3000, 4);
    drawn_parts.drew(3, 0x8000, 0x9000, 4);
    drawn_parts.forget(3, 0x8000, 0x9000);
    drawn_parts.record(0x2000, 0xA000, 5, 0, &drawn);
    CHECK(drawn.size() == 1 && drawn[0].first == 0x2000 && drawn[0].second == 0x3000);
    drawn.clear();
    drawn_parts.record(0x0, 0x1800, 6, 0, &drawn);
    CHECK(drawn.size() == 1 && drawn[0].first == 0x1000 && drawn[0].second == 0x1800);
    drawn.clear();
    drawn_parts.record(0x5000, 0x6000, 7, 0, &drawn);
    CHECK(drawn.empty());
    drawn_parts.record(0x1000, 0x3000, 8);   // (no list given: as before)
    drawn_parts.complete(8);
    // (parts known: newest is the newest done part, so a later write over the still drawn image is taken too)
    CHECK(drawn_parts.newest(0x1000, 0x3000, 1) == 8);
    {   // the parts written since the draw, image offsets, only done ones; a new draw forgets them
        std::vector<std::pair<uint64_t, uint64_t>> parts;
        CHECK(drawn_parts.written_parts(0x1000, 0x3000, 1, 8, parts));
        CHECK(parts.size() == 3 && parts[0].first == 0 && parts[0].second == 0x800);
        drawn_parts.drew(1, 0x1000, 0x3000, 9);
        CHECK(!drawn_parts.written_parts(0x1000, 0x3000, 1, 9, parts));
        drawn_parts.record(0x1000, 0x2000, 10);   // (one page of the drawn image)
        CHECK(!drawn_parts.written_parts(0x1000, 0x3000, 1, 10, parts));   // (not done yet)
        drawn_parts.complete(10);
        CHECK(drawn_parts.written_parts(0x1000, 0x3000, 1, 10, parts) && parts.size() == 1 && parts[0].first == 0 &&
              parts[0].second == 0x1000);
    }
    {   // review-b212-2: a finalized target never drawn again, 1-3 writes per pause open: each upload drops the parts it
        // took, so 17 write + upload rounds never reach kMaxParts (never the whole image, the flash)
        History rounds;
        std::vector<std::pair<uint64_t, uint64_t>> parts;
        rounds.watch(1, 0x100000, 0x200000);
        rounds.drew(1, 0x100000, 0x200000, 1);
        uint64_t v = 1;
        for (int round = 0; round < 17; ++round) {
            const uint64_t at = 0x100000 + (uint64_t)round * 0x2000;
            rounds.record(at, at + 0x1000, ++v);
            rounds.record(at + 0x8000 * 3, at + 0x8000 * 3 + 0x800, ++v);
            rounds.complete(v);
            CHECK(rounds.written_parts(0x100000, 0x200000, 1, v, parts) && parts.size() == 2);
            rounds.uploaded_parts(0x100000, 0x200000, 1, v);
            CHECK(!rounds.written_parts(0x100000, 0x200000, 1, v, parts));   // (nothing left to take)
        }
        // a part still running is kept for the next upload
        rounds.record(0x100000, 0x101000, v + 1);
        rounds.uploaded_parts(0x100000, 0x200000, 1, v + 1);
        rounds.complete(v + 1);
        CHECK(rounds.written_parts(0x100000, 0x200000, 1, v + 1, parts) && parts.size() == 1);
    }
    {   // more than kMaxParts writes between uploads: one part covering them all, still not the whole image
        History many;
        std::vector<std::pair<uint64_t, uint64_t>> parts;
        many.watch(1, 0x100000, 0x200000);
        many.drew(1, 0x100000, 0x200000, 1);
        for (uint64_t i = 0; i <= 16; ++i)
            many.record(0x110000 + i * 0x2000, 0x110000 + i * 0x2000 + 0x100, 2 + i);
        many.complete(2 + 16);
        CHECK(many.written_parts(0x100000, 0x200000, 1, 2 + 16, parts) && parts.size() == 1 &&
              parts[0].first == 0x10000 && parts[0].second == 0x10000 + 16 * 0x2000 + 0x100);
    }
    {   // row 322: an image drawn in this present is not reported for write-back; one drawn before is
        History frames;
        std::vector<std::pair<uint64_t, uint64_t>> wb;
        frames.watch(1, 0x10000, 0x20000);
        frames.drew(1, 0x10000, 0x20000, 1, 0, 7);
        frames.record(0x10000, 0x18000, 2, 0, &wb, 7);
        CHECK(wb.empty());
        frames.record(0x10000, 0x18000, 3, 0, &wb, 8);
        CHECK(wb.size() == 1 && wb[0].first == 0x10000 && wb[0].second == 0x18000);
    }
    {   // a write over one 4 KB page of a drawn 1920 x 1080 RGBA8 target (tile_h 4: 8 KB GOB columns, 30 a row): only the
        // GOB column that page is in is uploaded, nothing else of the image
        std::vector<mkwvk::drawn_parts::Rect> rects;
        const uint64_t block = 512ull << 4, row = 30 * block;
        mkwvk::drawn_parts::blocks({{5 * row + 3 * block, 5 * row + 3 * block + 0x1000}}, 0, row, 9, block, rects);
        CHECK(rects.size() == 1 && rects[0].row == 5 && rects[0].col0 == 3 && rects[0].col1 == 4);
        // one range over a row's end: two rects; two in one column: one; outside the level: none
        mkwvk::drawn_parts::blocks({{row - 100, row + 100}, {row + 10, row + 20}, {9 * row, 10 * row}}, 0, row, 9, block, rects);
        CHECK(rects.size() == 2 && rects[0].row == 0 && rects[0].col0 == 29 && rects[0].col1 == 30 && rects[1].row == 1 &&
              rects[1].col0 == 0 && rects[1].col1 == 1);
    }
#ifdef DRAWN_HISTORY_BTREE
    {   // the bridge (a mode switch): parts, the present of the draw and parts_whole go both ways
        mkwvk::GpuWriteHistory legacy;
        History fast;
        std::vector<std::pair<uint64_t, uint64_t>> parts, wb;
        legacy.watch(1, 0x100000, 0x200000);
        legacy.drew(1, 0x100000, 0x200000, 1, 0, 5);
        legacy.record(0x101000, 0x102000, 2);
        legacy.complete(2);
        fast.sync_from(legacy);
        CHECK(fast.written_parts(0x100000, 0x200000, 1, 2, parts) && parts.size() == 1 && parts[0].first == 0x1000);
        fast.record(0x100000, 0x100800, 3, 0, &wb, 5);   // (drawn in present 5: not reported in it)
        CHECK(wb.empty());
        fast.complete(3);
        mkwvk::GpuWriteHistory back;
        fast.sync_to(back);
        CHECK(back.written_parts(0x100000, 0x200000, 1, 3, parts) && parts.size() == 2);
        back.record(0x100000, 0x100800, 4, 0, &wb, 6);
        CHECK(wb.size() == 1);
    }
#endif
    std::printf("PASS drawn parts (%s)\n", HISTORY_NAME);
    return 0;
}
