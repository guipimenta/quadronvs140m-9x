/* A user index packet can read complete vertex records in a single copy
 * when the GL input layout is exactly the NV50 inline packet layout.
 * Keep only the pointer for this draw. No vertex or index data is cached. */
static const uint8_t *
nv50_packed_source(const struct nv50_context *nv50)
{
   const struct nv50_vertex_stateobj *v = nv50->vertex;
   const unsigned stride = v->vertex_size * 4;
   uintptr_t base = 0;
   unsigned bytes = 0;
   if (v->need_conversion || v->instance_bufs || !v->num_elements ||
       stride < 20 || stride > 40)
      return NULL;
   for (unsigned i = 0; i < v->num_elements; i++) {
      const struct pipe_vertex_element *e = &v->element[i].pipe;
      unsigned b = e->vertex_buffer_index;
      if (b >= nv50->num_vtxbufs || v->strides[b] != stride ||
          !nv50->vtxbuf[b].is_user_buffer || !nv50->vtxbuf[b].buffer.user)
         return NULL;
      const uintptr_t ptr = (uintptr_t)nv50->vtxbuf[b].buffer.user;
      if (ptr > UINTPTR_MAX - e->src_offset)
         return NULL;
      const uintptr_t address = ptr + e->src_offset;
      if (!i) {
         base = address;
         if (base > UINTPTR_MAX - stride)
            return NULL;
      }
      if (address != base + bytes)
         return NULL;
      const unsigned size = util_format_get_blocksize(e->src_format);
      if (!size || (size & 3) || size > stride - bytes)
         return NULL;
      bytes += size;
   }
   return bytes == stride ? (const uint8_t *)base : NULL;
}

static inline void
nv50_packed_emit(uint32_t *dst, const uint8_t *base, unsigned words,
                 const uint16_t *indices, unsigned count)
{
   /* Constant lengths keep GCC from calling memcpy once per vertex. */
#define NV50_EMIT_WORDS(n) case n: \
   for (unsigned i = 0; i < count; i++) \
      memcpy(dst + i * (n), base + (size_t)indices[i] * (4 * (n)), 4 * (n)); \
   break
   switch (words) {
      NV50_EMIT_WORDS(5);
      NV50_EMIT_WORDS(6);
      NV50_EMIT_WORDS(7);
      NV50_EMIT_WORDS(8);
      NV50_EMIT_WORDS(9);
      NV50_EMIT_WORDS(10);
   }
#undef NV50_EMIT_WORDS
}
