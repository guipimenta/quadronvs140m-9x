"""Exercise the exact NV50 validation loop start and the original dependency table."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def test(src):
    nv = src/'gallium/drivers/nouveau/nv50'
    s = (nv/'nv50_state_validate.c').read_text()
    defs = re.findall(r'^#define NV50_NEW_3D_.*$', (nv/'nv50_context.h').read_text(),re.M)
    table = s.split('validate_list_3d[] = {')[1].split('};')[0]
    table = re.sub(r'\{\s*nv50_\w+,', '{', table)
    pos = s.index('unsigned first = 0;', s.index('bool\nnv50_state_validate('))
    selector = s[pos:s.index('for (i = first;',pos)]
    program = r'''
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#define WIN9X
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(a[0]))
''' + '\n'.join(defs) + '''
struct entry { uint32_t states; };
static const struct entry validate_list_3d[] = {
''' + table + '''
};
static unsigned start(uint32_t state_mask, const struct entry *validate_list, unsigned size) {
''' + selector + '''
   return first;
}
int main(void) {
   unsigned n = ARRAY_SIZE(validate_list_3d);
   unsigned short_count = 0;
   const struct entry other[] = {{0}};
   for (uint32_t mask = 1; mask < (1u << 24); ++mask) {
      unsigned first = start(mask, validate_list_3d, n);
      assert(first < n);
      /* The suffix is unchanged, so any skipped callback must be inactive. */
      for (unsigned i = 0; i < first; i++)
         assert(!(validate_list_3d[i].states & mask));
      short_count += !!first;
      assert(!start(mask, other, n));
      assert(!start(mask, validate_list_3d, n-1));
   }
   assert(short_count == 31);
   assert(!start(UINT32_MAX, validate_list_3d, n));
   puts("PASS 16777215 nonzero NV50 masks including reserved bits, 31 shortcuts");
}
'''
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        c = folder/'test.c'
        c.write_text(program)
        for opts in ([],['-DNV50_SCISSORS_CLIPPING']):
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=undefined,address', '-fno-sanitize-recover=all',
                            '-no-pie',*opts,str(c),'-o',str(folder/'test')],check=True)
            subprocess.run([str(folder/'test')],check=True)


if __name__ == '__main__':
    test(Path(sys.argv[1]))
