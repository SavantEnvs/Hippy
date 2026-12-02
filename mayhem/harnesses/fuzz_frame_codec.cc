// Fuzz hippy::devtools::FrameCodec::Decode: the devtools TCP tunnel frame
// reassembly (flag + big-endian body length + body), fed in fuzzer-chosen
// chunks the way socket reads deliver it.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "tunnel/tcp/frame_codec.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  hippy::devtools::FrameCodec codec;
  volatile uint32_t sink = 0;
  codec.SetDecodeCallback([&sink](void* body, int32_t len, uint8_t flag) {
    const uint8_t* p = static_cast<const uint8_t*>(body);
    for (int32_t i = 0; i < len; i++) sink = sink + p[i];
    sink = sink + flag;
  });
  // First byte: chunk size (0 => whole remaining input in one read).
  size_t chunk = data[0];
  data++;
  size--;
  while (size > 0) {
    size_t n = (chunk == 0 || chunk > size) ? size : chunk;
    std::vector<uint8_t> buf(data, data + n);  // Decode takes a mutable buffer
    codec.Decode(buf.data(), static_cast<int32_t>(n));
    data += n;
    size -= n;
  }
  return 0;
}
