"""Replay adds, resets and validations using the experimental shim's actual functions."""
from pathlib import Path
import subprocess
import sys
import tempfile


def functions(s):
    body = s[s.index('static void shim_list_tail('):]
    return body[:body.index('\n}', body.index('void nouveau_bufctx_reset(')) + 2]


def main(shim):
    s = shim.read_text()
    struct = s[s.index('struct shim_bufctx {'):].split('};', 1)[0] + '};'
    body = functions(s)
    original = Path(__file__).resolve().parents[2]/'driver/vmdisp9x-nv/nvshim.c'
    control = functions(original.read_text())
    for name in ('shim_list_tail', 'bufctx_relink', 'bufctx_validated', 'bufctx_add',
                 'nouveau_bufctx_refn', 'nouveau_bufctx_mthd', 'nouveau_bufctx_reset'):
        control = control.replace(name + '(', 'old_' + name + '(')
    src = r"""
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#define SHIM_MAXREF 2048
struct list_head { struct list_head *prev, *next; };
struct nouveau_bufctx { struct list_head pending, current; };
struct nouveau_bo { unsigned i; };
struct nouveau_bufref {
    struct list_head thead;
    struct nouveau_bo *bo;
    uint32_t packet, data, flags, vor, tor;
};
static uint64_t g_st_kc[5];
static unsigned mode;
unsigned p8_mode(void) { return mode; }
static uint64_t shim_tsc(void) { return 0; }
static struct { unsigned skips; } P8;
""" + struct + control + body + r"""
static struct shim_bufctx baseline, candidate;
static struct nouveau_bo objects[128];
static void check(struct shim_bufctx *b, int current)
{
    struct list_head *head = current ? &b->base.current : &b->base.pending;
    struct list_head *last = head;
    for (int i = 0; i < b->nref; i++) {
        if (b->cur[i] != current) continue;
        struct list_head *next = &b->refs[i].thead;
        assert(next->prev == last && last->next == next);
        last = next;
    }
    assert(last->next == head && head->prev == last);
}
int main(void)
{
    old_bufctx_relink(&baseline);
    bufctx_relink(&candidate);
    srand(3130);
    for (unsigned k = 0; k < 120000; ++k) {
        unsigned op = rand() % 8, bin = rand() % 48, obj = rand() % 128;
        for (int j = 0; j < 2; ++j) {
            struct shim_bufctx *b = j ? &candidate : &baseline;
            mode = j && (k < 60000 || (k / 17) % 2);
            if (!j) {
                if (op < 3) old_bufctx_add(b, bin, &objects[obj], k);
                else if (op < 6) old_nouveau_bufctx_reset(&b->base, bin);
                else old_bufctx_validated(b);
            }
            else if (op < 3) bufctx_add(b, bin, &objects[obj], k);
            else if (op < 6) nouveau_bufctx_reset(&b->base, bin);
            else bufctx_validated(b);
            check(b, 0);
            check(b, 1);
        }
        assert(baseline.nref == candidate.nref);
        for (int i = 0; i < candidate.nref; ++i) {
            assert(baseline.cur[i] == candidate.cur[i]);
            assert(baseline.bin[i] == candidate.bin[i]);
            assert(baseline.refs[i].bo == candidate.refs[i].bo);
            assert(baseline.refs[i].flags == candidate.refs[i].flags);
        }
    }
    printf("PASS 120000 operations");
    if (P8.skips) printf(", %u empty resets skipped", P8.skips);
    puts("");
}
"""
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder)/'replay'
        subprocess.run(['cc', '-x', 'c', '-', '-Wall', '-Werror', '-O2',
                        '-fsanitize=address,undefined', '-o', exe],
                       text=True, input=src, check=True)
        subprocess.run([exe], check=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]))
