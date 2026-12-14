/* SPDX-License-Identifier: GPL-3.0-or-later
   label-mod: text over the world (docs/mods.md "Text over the world", mod API version 5). F9 puts "label-mod" in
   light blue over the place where Link stands now; it stays at that spot as he walks off. F10 takes it away. The
   text sits on one of the game's own balloons, as another player's name tag does, and hides by itself off the
   picture, in a menu or the pause menu; a scene change takes it away (press F9 again).

   Link is found the documented way, through api->read: the game's live actor list (main + 0x4e91888 -> the actor
   manager; manager + 0x118 -> its lists; the list head at lists + 0x670, a ring of nodes, each node's owner at
   node + 0x10 and an actor's own node at actor + 0x538), the first present actor (u32 state at actor + 0x2c == 4)
   named Player_Child or Player_Adult (actor + 0x260 -> its name); his place is 3 floats at actor + 0x31c. */
#include <string.h>

#include "coop_mod_api.h"

static const CoopModApi *api;

static int read_u64(uint64_t address, uint64_t *out) { return api->read(address, out, sizeof *out); }

static int named(uint64_t actor, const char *name) {
    uint64_t text = 0;
    char buf[16];
    size_t n = strlen(name);
    if (n + 1 > sizeof buf || !read_u64(actor + 0x260, &text) || text == 0 || !api->read(text, buf, n + 1)) return 0;
    return memcmp(buf, name, n) == 0 && buf[n] == 0;
}

static uint64_t find_link(void) {
    uint64_t manager = 0, lists = 0, head, node = 0, owner;
    uint32_t state;
    int walked;
    if (!read_u64(api->main_base() + 0x4e91888, &manager) || manager == 0 || !read_u64(manager + 0x118, &lists) ||
        lists == 0) {
        return 0;
    }
    head = lists + 0x670;
    if (!read_u64(head, &node)) return 0;
    for (walked = 0; node != 0 && node != head && walked < 8192; ++walked) {
        owner = 0;
        state = 0;
        if (read_u64(node + 0x10, &owner) && owner != 0 && owner + 0x538 == node &&
            api->read(owner + 0x2c, &state, sizeof state) && state == 4 &&
            (named(owner, "Player_Child") || named(owner, "Player_Adult"))) {
            return owner;
        }
        if (!read_u64(node, &node)) return 0;
    }
    return 0;
}

static int key(void *user, uint32_t vk, int down, int repeat) {
    float at[3];
    uint64_t link;
    (void)user;
    if (!down || repeat) return 0;
    if (vk == 0x78) { /* F9 */
        link = find_link();
        if (link == 0 || !api->read(link + 0x31c, at, sizeof at)) {
            api->log(api, "F9: Link not found (not in play?)");
            return 1;
        }
        api->log(api, api->label_set(api, 0, "label-mod", 0x40C0FFu, at[0], at[1], at[2]) ? "F9: label set"
                                                                                       : "F9: label refused");
        return 1;
    }
    if (vk == 0x79) { /* F10 */
        api->log(api, api->label_clear(api, 0) ? "F10: label cleared" : "F10: no label");
        return 1;
    }
    return 0;
}

COOP_MOD_EXPORT int coop_mod_start(const CoopModApi *a) {
    /* label_set is version 5: an older co-op refuses this mod already (mod.json "api": 5), checked here too */
    if (a->version < 5 || a->size < offsetof(CoopModApi, label_clear) + sizeof a->label_clear) {
        a->log(a, "needs mod API version 5 (labels)");
        return 0;
    }
    api = a;
    api->on_key(api, key, 0);
    api->log(api, "F9 puts a label where Link stands, F10 takes it away");
    return 1;
}
