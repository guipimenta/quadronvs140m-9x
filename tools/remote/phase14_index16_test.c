#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phase14_index16.h"
int main(void)
{
   uint32_t seed=17;
   unsigned trials=0;
   for (unsigned n=1; n<=2049; ++n) {
      for (unsigned offset=0; offset<16; ++offset) {
         unsigned char *mem=malloc(offset+2*n);
         assert(mem);
         unsigned char *p=mem+offset;
         unsigned low=65535, high=0, a, b;
         for (unsigned i=0;i<n;++i) {
            seed=1664525u*seed+1013904223u;
            uint16_t v=seed>>16;
            if (offset==0) v=65535;
            if (offset==1) v=0;
            if (offset==2) v=i%2 ? 0x8000 : 0x7fff;
            if (offset==3) v=i==n-1 ? 0 : 0x8000;
            if (v<low) low=v;
            if (v>high) high=v;
            memcpy(p+2*i,&v,2);
         }
         nv14_range16(p,n,&a,&b);
         assert(a==low && b==high);
         free(mem);
         ++trials;
      }
   }
   printf("PASS %u ranges including unaligned starts, short tails and all-ones indices\n",trials);
}
