"""Exercise CSO matches, key changes, failed binds and state restoration."""
from pathlib import Path
import subprocess
import tempfile

from phase14_lookup import FIELDS, LOOKUP, BIND, RESET, SAMPLER

TEST = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#define WIN9X
#define PIPE_SHADER_FRAGMENT 1
struct pipe_vertex_element { unsigned format, offset, stride; };
struct key { unsigned count; struct pipe_vertex_element data[8]; };
struct cso_sampler { unsigned state[8]; void *data; };
struct context {
   void *velements;
   struct { struct cso_sampler *cso_samplers[2]; void *samplers[2]; } samplers[2];
""" + FIELDS + r"""
};
static void *lookup(struct context *ctx, struct key *velems)
{
   unsigned key_size = sizeof(unsigned) + sizeof(struct pipe_vertex_element) * velems->count;
""" + LOOKUP + r"""
   return NULL;
}
static void store(struct context *ctx, struct key *velems, void *handle)
{
   ctx->velements = handle;
""" + BIND + r"""
}
static void restore(struct context *ctx,void *saved)
{
   ctx->velements = saved;
""" + RESET + r"""
}
static bool match(struct context *ctx, unsigned shader_stage, unsigned idx,
                  const unsigned *templ, size_t size)
{
""" + SAMPLER + r"""
   return false;
}
int main(void)
{
   struct context c = {0};
   struct key k={0};
   unsigned hits=0;
   int a,b;
   for (unsigned i=0; i<8; ++i)
      k.data[i] = (struct pipe_vertex_element){i+1,4*i,32};
   for (unsigned count=1; count<=8; ++count) {
      k.count = count;
      store(&c, &k, &a);
      assert(lookup(&c,&k)==(count<=4?&a:NULL));
      for (unsigned j=0; j<sizeof(k); ++j) {
         struct key alt=k;
         ((unsigned char *)&alt)[j] ^= 1;
         bool expect = count<=4 && j>=4+count*sizeof(k.data[0]);
         assert(lookup(&c,&alt)==(expect?&a:NULL));
         ++hits;
      }
      restore(&c, &b); assert(!lookup(&c,&k));
      store(&c, &k, NULL); assert(!lookup(&c,&k));
      store(&c, &k, &a); restore(&c, NULL); assert(!lookup(&c,&k));
   }
   struct cso_sampler s = {{1,2,3,4,5,6,7,8},&b};
   unsigned templ[8];
   memcpy(templ,s.state,sizeof(templ));
   assert(!match(&c,1,0,templ,sizeof(templ)));
   c.samplers[1].cso_samplers[0]=&s;
   c.samplers[1].samplers[0]=&a;
   assert(!match(&c,1,0,templ,sizeof(templ)));
   c.samplers[1].samplers[0]=&b;
   assert(match(&c,1,0,templ,sizeof(templ)));
   assert(!match(&c,1,1,templ,sizeof(templ)));
   assert(!match(&c,0,0,templ,sizeof(templ)));
   assert(!match(&c,1,0,NULL,sizeof(templ)));
   for (unsigned bytes=4;bytes<=sizeof(templ);bytes+=4) {
      for (unsigned i=0;i<sizeof(templ);++i) {
         ((unsigned char *)templ)[i]^=1;
         assert(match(&c,1,0,templ,bytes)==(i>=bytes));
         ((unsigned char *)templ)[i]^=1;
         ++hits;
      }
   }
   assert(hits==1056);
}
"""

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'check'
        subprocess.run(['cc', '-O2', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-no-pie', '-x', 'c', '-', '-o', str(exe)],
                       input=TEST, text=True, check=True)
        subprocess.run([str(exe)], check=True)
        print('PASS 1056 key mutations plus bind, restore and reset checks')
