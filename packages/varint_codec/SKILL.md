# varint_codec
Unsigned LEB128 + Protobuf ZigZag (0-libc).
- `uleb128_encode(v,dst,cap)->1..10|-1`
- `uleb128_decode(src,n,out)->1..10|-1|-2`
- `zigzag_encode(v)` / `zigzag_decode(u)`.
