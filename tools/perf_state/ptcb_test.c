/* Host test of nv50_push_user_constbuf (patches/nv50-user-constants.patch): random tables and sizes, two contexts on one
 * screen with their own command buffers, submitted in the order of the context switches.
 *   F=<mesa-25.1.x>/src/gallium/drivers/nouveau/nv50/nv50_shader_state.c
 *   { echo 'static inline uint32_t'; sed -n '/^nv50_vec4_diff/,/^}/p' $F; echo 'static void'; sed -n '/^nv50_push_user_constbuf/,/^}/p' $F; } > cb_func.h
 *   gcc -O1 -g -fsanitize=address,undefined -I. ptcb_test.c -o t && ./t
 * -DNO_RESET leaves out the reset at the context switch and must fail. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MIN2(a,b) ((a)<(b)?(a):(b))
#define MAX2(a,b) ((a)>(b)?(a):(b))
#define NV04_PFIFO_MAX_PACKET_LEN 2047
#define WORDS (0x10000/4)
struct nouveau_pushbuf { uint32_t *cur, *base; };
struct nv50_screen { struct { unsigned words; uint32_t data[WORDS]; } user_cb[3]; };
struct nv50_context { struct { struct nouveau_pushbuf *pushbuf; } base; struct { struct { const uint8_t *data; } u; unsigned size; } constbuf[3][1]; struct nv50_screen *screen; };
#define PUSH_SPACE(p,n) ((void)0)
#define NV50_3D(x) x
enum { CB_ADDR = 1, DATA0 = 2 };
#define CB_DATA(i) DATA0
#define PUSH_DATA(p,v) (*(p)->cur++ = (v))
#define BEGIN_NV04(p,m,n) PUSH_DATA(p, (m) << 16 | (n))
#define BEGIN_NI04(p,m,n) PUSH_DATA(p, (m) << 16 | (n))
#define PUSH_DATAp(p,d,n) (memcpy((p)->cur, d, (n) * 4), (p)->cur += (n))
#include "cb_func.h"

static uint32_t gpu[128][WORDS], store[2][3 * WORDS * 4], tab[2][3][WORDS];
static unsigned long sent;
static void submit(struct nouveau_pushbuf *p)
{
    unsigned addr = 0, b = 0;
    for (uint32_t *q = p->base; q < p->cur; ) {
        unsigned m = *q >> 16, n = *q & 0xffff; ++q;
        if (m == CB_ADDR) { b = *q & 0xff; addr = *q >> 8; ++q; }
        else { if (m != DATA0 || !n || n > NV04_PFIFO_MAX_PACKET_LEN || addr + n > WORDS) { puts("bad packet"); exit(1); } memcpy(&gpu[b][addr], q, n * 4); addr += n; q += n; sent += n; }
    }
    p->cur = p->base;
}
int main(void)
{
    static struct nv50_screen scr; static struct nouveau_pushbuf pb[2]; static struct nv50_context c[2]; int cur = 0; unsigned long full = 0, checks = 0;
    static const unsigned sizes[] = {16, 96, 816, 816, 816, 818, 1, 3, 1023, 4096, 5001, WORDS};
    srand(7); putenv("NV50_CB_FULL="); unsetenv("NV50_CB_FULL");
    for (int i = 0; i < 2; ++i) { pb[i].base = pb[i].cur = store[i]; c[i].base.pushbuf = &pb[i]; c[i].screen = &scr; }
    for (int step = 0; step < 300000; ++step) {
        if (rand() % 40 == 0) {     /* the other context goes on: the first one's commands are submitted before */
            submit(&pb[cur]); cur ^= 1;
#ifndef NO_RESET
            for (int s = 0; s < 3; ++s) scr.user_cb[s].words = 0;
#endif
            if (rand() % 2) for (int s = 0; s < 3; ++s) memset(gpu[123 + s], 0xee, sizeof gpu[0]);  /* and the buffer may hold anything */
        }
        int s = rand() % 3; unsigned words = sizes[rand() % (rand() % 50 ? 6 : 12)]; uint32_t *t = tab[cur][s];
        for (int k = rand() % 5; k > 0; --k) { unsigned a = rand() % words, n = 1 + rand() % 20; for (; n && a < words; --n, ++a) t[a] = rand() % 3 ? (uint32_t)rand() : 0x80000000u; }
        c[cur].constbuf[s][0].u.data = (const uint8_t *)t; c[cur].constbuf[s][0].size = words * 4;
        nv50_push_user_constbuf(&c[cur], s, 123 + s, words); submit(&pb[cur]); full += words; ++checks;
        if (memcmp(gpu[123 + s], t, words * 4)) { printf("FAIL at step %d: stage %d, %u words\n", step, s, words); return 1; }
    }
    printf("PASS: %lu uploads, %lu words instead of %lu\n", checks, sent, full); return 0;
}
