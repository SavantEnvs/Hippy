// Fuzz footstone::Deserializer: the V8-style value format that carries every
// value crossing the JS <-> native bridge. Decodes, then re-serializes the
// decoded value and decodes that again.
#include <cstddef>
#include <cstdint>

#include "footstone/deserializer.h"
#include "footstone/hippy_value.h"
#include "footstone/serializer.h"

using footstone::value::Deserializer;
using footstone::value::HippyValue;
using footstone::value::Serializer;
using footstone::value::SerializerHelper;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  Deserializer d(data, size);
  if (!d.ReadHeader()) return -1;
  HippyValue v;
  if (!d.ReadValue(v)) return 0;

  Serializer s;
  s.WriteHeader();
  s.WriteValue(v);
  auto buf = s.Release();
  Deserializer d2(buf.first, buf.second);
  HippyValue v2;
  if (d2.ReadHeader()) d2.ReadValue(v2);
  (void)(v == v2);
  SerializerHelper::DestroyBuffer(buf);
  return 0;
}
