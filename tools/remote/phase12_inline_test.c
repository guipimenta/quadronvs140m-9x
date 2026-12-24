/* Compile the actual gather against a minimal fixture. Each valid stream ends
 * on the allocation boundary. Exercise offset, stride and pointer changes. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
struct pipe_vertex_element { unsigned vertex_buffer_index, src_offset, src_format; };
struct nv50_vertex_stateobj {
   unsigned vertex_size, need_conversion, instance_bufs, num_elements, strides[10];
   struct { struct pipe_vertex_element pipe; } element[10];
};
struct nv50_context {
   struct nv50_vertex_stateobj *vertex;
   unsigned num_vtxbufs;
   struct { unsigned is_user_buffer; struct { void *user; } buffer; } vtxbuf[10];
};
static unsigned util_format_get_blocksize(unsigned fmt) { return fmt; }
#include "phase12_inline.h"

int main(void)
{
   struct nv50_vertex_stateobj v = {0};
   struct nv50_context c = { .vertex=&v };
   uint16_t idx[256];
   uint32_t out[256*10+2], ref[256*10+2];
   unsigned total=0;
   srand(933);
   for (unsigned words=5; words<=10; ++words) {
      const size_t stride=words*4;
      for (unsigned offset=0; offset<4; ++offset) {
         uint8_t *data=malloc(65536*stride+offset);
         assert(data);
         uint8_t *in=data+offset;
         for (size_t i=0;i<65536*stride;++i) in[i]=rand();
         for (unsigned it=0;it<512;++it) {
            v.vertex_size=words;
            unsigned n=0;
            for (unsigned pos=0;pos<words;n++) {
               unsigned width=1+rand()%((words-pos)<4 ? words-pos : 4);
               unsigned skip=rand()%(pos*4+1);
               v.element[n].pipe=(struct pipe_vertex_element){n,skip,width*4};
               c.vtxbuf[n].is_user_buffer=1;
               c.vtxbuf[n].buffer.user=in+pos*4-skip;
               v.strides[n]=stride;
               pos+=width;
            }
            c.num_vtxbufs=v.num_elements=n;
            assert(nv50_packed_source(&c)==in);
            unsigned count=rand()%257;
            memset(out,0x7f,sizeof(out));
            memcpy(ref,out,sizeof(ref));
            for (unsigned j=0;j<count;++j) {
               idx[j]=j==0 ? 65535 : j==1 ? 0 : rand()%65536;
               unsigned written=0;
               for (unsigned i=0;i<n;i++) {
                  const struct pipe_vertex_element *e=&v.element[i].pipe;
                  const uint8_t *ptr=c.vtxbuf[i].buffer.user;
                  memcpy(&ref[1+j*words+written],ptr+e->src_offset+idx[j]*stride,e->src_format);
                  written+=e->src_format/4;
               }
               assert(written==words);
            }
            nv50_packed_emit(out+1,in,words,idx,count);
            assert(!memcmp(out,ref,sizeof(out)));
            total+=count;
            unsigned k=rand()%n;
            v.need_conversion=1; assert(!nv50_packed_source(&c)); v.need_conversion=0;
            v.instance_bufs=1; assert(!nv50_packed_source(&c)); v.instance_bufs=0;
            c.num_vtxbufs=n-1; assert(!nv50_packed_source(&c)); c.num_vtxbufs=n;
            c.vtxbuf[k].is_user_buffer=0; assert(!nv50_packed_source(&c));
            c.vtxbuf[k].is_user_buffer=1;
            v.strides[k]+=4; assert(!nv50_packed_source(&c)); v.strides[k]-=4;
            v.element[k].pipe.src_format--; assert(!nv50_packed_source(&c));
            v.element[k].pipe.src_format++;
            if (n>1) {
               v.element[k].pipe.src_offset++;
               assert(!nv50_packed_source(&c));
            }
         }
         free(data);
      }
   }
   printf("PASS %u indexed vertices, 12288 packets and fallback checks\n",total);
}
