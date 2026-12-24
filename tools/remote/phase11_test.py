"""Exercise startup guard and real GL state branches of two private HAL builds."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

from phase11_gate import check_game, ready
from phase11_launch import GAME, launch
from phase10_sampler_test import extract


class LaunchTest(unittest.TestCase):
    def test_undisturbed_intro(self):
        remote = Mock()
        events = []
        def util(*args, **kwargs):
            events.append(args)
            return 0, {'wins': 'Progman "Program Manager"',
                       'dir': 'gta3.exe 123', 'ps': 'Explorer'}.get(args[0],'')
        remote.util.side_effect = util
        remote.c.ping.side_effect = lambda: events.append('ping')
        with TemporaryDirectory() as d, patch('phase11_launch.length',return_value=500), \
                patch('phase11_launch.time.sleep',side_effect=events.append), \
                patch('phase11_launch.check_game') as gate:
            output = Path(d)/'g'
            launch(remote,output,True)
            self.assertEqual(events,[('ps',), ('dir', GAME), ('wins',),
                                     ('start', GAME+r'\gta3.exe'),145,'ping'])
            gate.assert_called_once_with(remote,500,output/'check1.log',output/'menu.png')
            self.assertEqual((output/'pre').read_text(),'500\n')

    def test_refuse_running_game_and_private_dll(self):
        for ps, files in [('C:\\GTA3.EXE',''), ('p11hold.exe',''),
                          ('','mesa3d.dll 123'), ('','VMHAL3D.DLL 123')]:
            remote = Mock()
            remote.util.side_effect = [(0,ps), (0,files)]
            with TemporaryDirectory() as d, self.assertRaises(ValueError):
                launch(remote,Path(d)/'g')
            remote.c.ping.assert_not_called()


class GateTest(unittest.TestCase):
    def setUp(self):
        self.head = (b'[0] ==== shim log open, instance 1234\r\n'
                     b'[18] GPU channel acquired ok/owner 00000001 00000000\r\n')
        self.kicks = [f'[{t}] kick ok cnt/put/pgi {n:08x} 20400000 00000000\r\n'.encode()
                      for t,n in enumerate([0x261,0x27,0x70]+[12]*13, 100)]
        self.log = self.head + b''.join(self.kicks)

    def test_partial_or_interrupted(self):
        self.assertIsNone(ready(b''))
        self.assertIsNone(ready(self.log[:-1]))
        self.assertIsNone(ready(self.head+b''.join(self.kicks[:2])+
                                b'[144] bo_kind GART vm/size/kind 20800000 00200000 00000000\n'))

    def test_live(self):
        self.assertEqual(ready(self.log), (102,16))

    def test_even_tick_origin(self):
        self.assertEqual(ready(self.log.replace(b'[0]', b'[4294967295]')), (102,16))
        with self.assertRaises(ValueError):
            ready(self.log.replace(b'[0]', b'[500]'))

    def test_header_written_after_open(self):
        delayed = self.log.replace(b'[0]',b'[1]',1)
        self.assertEqual(ready(delayed), (102,16))
        with self.assertRaises(ValueError):
            ready(self.log+delayed)

    def test_no_screenshot_before_submissions(self):
        t = Mock()
        with patch('phase11_gate.read_new', return_value=self.head):
            with self.assertRaises(ValueError):
                check_game(t, 123, 'log', 'early.png')
        t.util.assert_not_called()

    def test_no_screenshot_of_other_window(self):
        t = Mock()
        t.util.return_value = 0, '00000010 Progman (0,0)-(640,480) "Program Manager"'
        with patch('phase11_gate.read_new', return_value=self.log):
            with self.assertRaises(ValueError):
                check_game(t, 123, 'log', 'wrong.png')
        t.util.assert_called_once_with('wins', echo=False)

    def test_no_capture_by_default(self):
        t = Mock()
        t.util.return_value = 0, '00000240 Grand theft auto 3   id 0      (0,0)-(640,480) "GTA3"'
        with patch('phase11_gate.read_new', return_value=self.log):
            self.assertEqual(check_game(t, 123, 'log'), (102, 16))
        t.util.assert_called_once_with('wins', echo=False)

    def test_stale_or_faulted(self):
        for data in (self.log*2, self.log+b'[200] GPU DEAD\n', self.log+b'[205] DllMain DETACH\n',
                     self.log.replace(b'00000070', b'00000071'),
                     self.log.replace(b'20400000 00000000', b'20400000 00000010'),
                     self.log.replace(b'[102]', b'[98]')):
            with self.assertRaises(ValueError):
                ready(data)


def state_test(base, state):
    old = (base/'mesa3d.c').read_text()
    new = (state/'mesa3d.c').read_text()
    buf = (state/'mesa3d_buffer.c').read_text()
    header = (state/'mesa3d.h').read_text()
    address = extract(header, 'struct mesa_address\n', 'struct mesa_array_desc')
    fields = extract(header, 'struct mesa_address address[', 'GLfloat applied_bias[MESA_TMU_MAX];') + 'GLfloat applied_bias[MESA_TMU_MAX];'
    recycle = extract(buf, 'ctx->address[se->tex->gltex', 'force = TRUE;')
    source = r'''
#include <assert.h>
#include <stdint.h>
#define MESA_TMU_MAX 8
#include <string.h>
#include <stdio.h>
typedef unsigned DWORD;
typedef int BOOL;
typedef float GLfloat;
enum { TRUE=1, GL_TEXTURE_2D=1, GL_TEXTURE_FILTER_CONTROL, GL_TEXTURE_LOD_BIAS,
       GL_TEXTURE_BORDER_COLOR, GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE,
       GL_CLAMP_TO_BORDER, GL_MIRROR_CLAMP_TO_EDGE };
enum { D3DTADDRESS_WRAP=1, D3DTADDRESS_MIRROR, D3DTADDRESS_CLAMP,
       D3DTADDRESS_BORDER, D3DTADDRESS_MIRRORONCE };
enum { D3DWRAPCOORD_0=1, D3DWRAPCOORD_1=2, D3DWRAPCOORD_2=4 };
enum { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R };
''' + address + 'typedef struct { '+fields+r''' } Ctx;
typedef struct { unsigned gltex; } Tex;
typedef struct { Tex *tex; } Image;
typedef struct { unsigned active,active_dxid,texaddr_u,texaddr_v,texaddr_w,wrap;
                 float border[4],miplodbias; } State;
typedef struct { unsigned wrap[3]; float border[4]; } Slot;
static Slot slots[2][2][520];
static float bias[2][2][8];
static unsigned mode,bank,bound,unit,writes[2],borders[2];
static void set(int target,int coord,int value){
    slots[mode][bank][bound].wrap[coord]=value;
    writes[mode]++;
}
static void color(int target,int key,const float *value){
    memcpy(slots[mode][bank][bound].border,value,16);
    borders[mode]++;
}
static void lod(int control,int key,float value){
    bias[mode][bank][unit]=value;
    writes[mode]++;
}
struct API { struct {
    void (*pglTexParameteri)(int,int,int);
    void (*pglTexParameterfv)(int,int,const float*);
    void (*pglTexEnvf)(int,int,float);
} proc; };
static struct API api={{set,color,lod}},*entry=&api;
#define GL_CHECK(cmd) cmd
static void gen(Ctx *ctx, Image *se) {
''' + recycle + '\n}\n'
    for i, code in enumerate((old,new)):
        lod = extract(code, '/* Bias is per unit.' if i else
                      'GL_CHECK(entry->proc.pglTexEnvf(GL_TEXTURE_FILTER_CONTROL,',
                      'switch(ts->dx_min)')
        wrap = extract(code, 'texture_addressing:', 'if(tmu == 0)')
        source += f'static void apply{i}(Ctx *ctx,State *ts,Image *image,int target,int tmu,int mip){{\n'
        source += 'if(mip){\n'+lod+'}\n'+wrap+'return;\n}\n'
    source += r'''
static uint32_t seed = 17;
static unsigned pick(unsigned n){
    seed = seed*1664525u+1013904223u;
    return (seed>>8)%n;
}
int main(void) {
    static Ctx contexts[2];
    State s={1,1,1,1,1,0,{0},0};
    for(unsigned k=0;k<200000;k++) {
        bank=pick(2); unit=pick(8);
        Ctx *ctx=&contexts[bank];
        bound=1+pick(6)+256*pick(3);
        Tex tex={bound}; Image se={&tex}, *image=&se;
        if (!pick(49)) {
            gen(ctx,&se);
            for(unsigned j=0;j<2;j++) memset(&slots[j][bank][bound],0,sizeof(Slot));
        }
        if (!pick(6)) {
            s.texaddr_u=1+pick(5); s.texaddr_v=1+pick(5);
            s.texaddr_w=1+pick(5); s.wrap=pick(8); s.miplodbias=pick(16)*.25f;
        } else if (!pick(4)) {
            s.texaddr_u=s.texaddr_v=s.texaddr_w=1; s.wrap=0; s.miplodbias=0;
        }
        s.border[pick(4)]=pick(255)/255.f;
        int target=pick(40)?GL_TEXTURE_2D:2, mip=pick(2);
        s.active_dxid=!!pick(30); s.active=s.active_dxid && pick(18);
        if (!s.active && pick(2)) image=NULL;
        if (!s.active && image) tex.gltex=1+pick(6);
        mode=0; apply0(ctx,&s,image,target,unit,mip);
        mode=1; apply1(ctx,&s,image,target,unit,mip);
        assert(!memcmp(&slots[0][bank][bound],&slots[1][bank][bound],sizeof(Slot)));
        assert(!memcmp(bias[0],bias[1],sizeof(bias[0])));
        assert(borders[0]==borders[1]);
    }
    assert(writes[1]<writes[0]);
    printf("PASS 200000 simulated state updates, wrap and bias calls %u -> %u\n",writes[0],writes[1]);
}
'''
    with TemporaryDirectory() as work:
        src = Path(work)/'test.c'
        binary = Path(work)/'test'
        src.write_text(source)
        subprocess.run(['cc','-O2','-ffast-math','-fno-omit-frame-pointer','-no-pie',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                        str(src),'-o',str(binary)],check=True)
        subprocess.run([binary],check=True)


if __name__ == '__main__':
    if len(sys.argv) == 3:
        state_test(*map(Path,sys.argv[1:]))
    unittest.main(argv=sys.argv[:1])
