# kv_compressed
Cross-bred RLE+KV store (0-libc).
- `kvz_new()->st`
- `kvz_put(st,k,kl,v,vl)->stored|-1` (auto-compresses runs >=3)
- `kvz_get(st,k,kl,dst,cap)->len|-1`.
