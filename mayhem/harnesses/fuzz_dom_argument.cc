// Fuzz hippy::dom::DomArgument: the BSON (footstone-serialized) arguments of
// CallFunction / UI function calls, converted to HippyValue and back.
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dom/dom_argument.h"
#include "footstone/hippy_value.h"

using footstone::value::HippyValue;
using hippy::dom::DomArgument;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  // A BSON argument is produced by footstone::Serializer, which always writes the
  // version header first (Serializer::WriteHeader), so it is never empty. (An empty
  // vector would hit Deserializer(const std::vector<uint8_t>&)'s &data[0].)
  if (size == 0) return -1;
  DomArgument a(std::vector<uint8_t>(data, data + size));
  HippyValue v;
  if (!a.ToObject(v)) return 0;
  DomArgument b(v);
  std::vector<uint8_t> out;
  b.ToBson(out);
  DomArgument c(a);
  HippyValue w;
  c.ToObject(w);
  (void)(v == w);
  return 0;
}
