"""Compile the two Win9x fast-path guards straight from the patched Mesa source."""
from pathlib import Path
import subprocess
import sys
import tempfile

from phase10_sampler_test import extract


def test(src):
    state = (src/'mesa/main/state.c').read_text()
    array = (src/'gallium/drivers/nouveau/nv50/nv50_vbo.c').read_text()
    shader = extract(state, 'if (texture_only && prevFP', '#endif')
    fifo = extract(array, 'if (nv50->vbo_fifo && nv50->vbo_push_hint &&', '#endif')
    assert '(new_state & prog_flags) == _NEW_TEXTURE_OBJECT' in state
    assert state.index('_mesa_update_texture_state(ctx)') < state.index('update_program(ctx,\n')
    assert state.index('update_program(ctx, false);') < state.index('new_prog_state |= update_program_constants(ctx)')
    assert 'st_invalidate_state(ctx);' in state
    code = r'''
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
enum {NV50_NEW_3D_VERTEX = 1u, NV50_NEW_3D_ARRAYS = 2u};
typedef struct {
    unsigned need_conversion, instance_bufs, num_elements;
} format;
typedef struct {
    unsigned vbo_fifo, vbo_push_hint, dirty_3d, vbo_constant, num_vtxbufs, vbo_user;
    struct {unsigned num_vtxelts;} state;
} context;
static unsigned emitted;
static void validate(context *nv50, format *vertex) {
''' + fifo + r'''
    emitted++;
}
#define BIT(i) ((mask>>(i))&1u)
static int select_program(unsigned mask) {
    bool texture_only = !BIT(0);
    const int a=0, b=1;
    const int *prevFP = BIT(1)?0:&a;
    const int *prevVP = BIT(2)?0:&b;
    struct {
        struct {const int *_Current;} FragmentProgram;
        struct {const int *_TnlProgram; bool _UsesTnlProgram;} VertexProgram;
    } obj = {{BIT(3)?&b:&a},{BIT(4)?&a:&b,!BIT(5)}}, *ctx=&obj;
    bool vsProg=BIT(6), gsProg=BIT(7), tesProg=BIT(8), tcsProg=BIT(9);
    bool csProg=BIT(10),prevGP=BIT(11),prevTEP=BIT(12),prevTCP=BIT(13),prevCP=BIT(14);
''' + shader + r'''
    return 1;
}
int main(void) {
    unsigned hits=0;
    for(unsigned mask=0;mask<(1u<<15);mask++)
        assert(select_program(mask) == (mask != 0));
    for(unsigned count=0;count<=32;count++) {
        for(unsigned mask=0;mask<512;mask++) {
            unsigned bits = count<32 ? (1u<<count)-1u : ~0u;
            context c = {!BIT(0), !BIT(1), NV50_NEW_3D_ARRAYS|BIT(2),
                         BIT(3), count, bits^BIT(4), {3+BIT(5)}};
            format v = {BIT(6),BIT(7),3};
            if (BIT(8)) c.dirty_3d=~0u; /* switched context */
            unsigned before=emitted;
            validate(&c,&v);
            assert((before==emitted)==(!mask && count>0 && count<32));
            hits+=before==emitted;
        }
    }
    assert(hits==31);
    puts("PASS 32768 shader selection cases and 16896 vertex state cases");
}
'''
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/'guard.c'
        path.write_text(code)
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-O2','-no-pie',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                        str(path),'-o',str(path.with_suffix(''))], check=True)
        subprocess.run([str(path.with_suffix(''))], check=True)


if __name__ == '__main__':
    test(Path(sys.argv[1]))
