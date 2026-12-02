// Fuzz footstone string_view transcoding (StringViewUtils::ConvertEncoding and
// friends): the Latin1/UTF-8/UTF-16/UTF-32 conversions applied to strings
// crossing the JS bridge.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "footstone/string_view.h"
#include "footstone/string_view_utils.h"

using footstone::stringview::string_view;
using footstone::stringview::StringViewUtils;

static void Exercise(const string_view& sv) {
  static const string_view::Encoding kEnc[] = {
      string_view::Encoding::Latin1, string_view::Encoding::Utf8,
      string_view::Encoding::Utf16, string_view::Encoding::Utf32};
  size_t total = 0;
  for (auto e : kEnc) {
    // CovertToLatin only implements Latin1 -> Latin1; any other source is
    // FOOTSTONE_UNIMPLEMENTED (an intentional abort), so it is not a valid call.
    if (e == string_view::Encoding::Latin1 && sv.encoding() != e) continue;
    string_view out = StringViewUtils::ConvertEncoding(sv, e);
    total += StringViewUtils::GetLength(out);
    total += std::hash<string_view>{}(out);
    (void)(out == sv);
    size_t len = StringViewUtils::GetLength(out);
    if (len > 0) {
      size_t pos = StringViewUtils::FindLastOf(out, static_cast<string_view::char8_t_>('/'), '/', u'/', U'/');
      if (pos != StringViewUtils::npos) {
        string_view sub = StringViewUtils::SubStr(out, pos, len);
        total += StringViewUtils::GetLength(sub);
      }
      string_view sub2 = StringViewUtils::SubStr(out, len / 2, len);
      total += StringViewUtils::GetLength(sub2);
    }
  }
  volatile size_t sink = total;
  (void)sink;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  uint8_t sel = data[0] & 3;
  data++;
  size--;
  switch (sel) {
    case 0:
      Exercise(string_view(reinterpret_cast<const char*>(data), size));
      break;
    case 1:
      Exercise(string_view(string_view::u8string(
          reinterpret_cast<const string_view::char8_t_*>(data), size)));
      break;
    case 2: {
      std::u16string s(size / 2, u'\0');
      if (!s.empty()) memcpy(&s[0], data, s.size() * 2);
      Exercise(string_view(std::move(s)));
      break;
    }
    default: {
      std::u32string s(size / 4, U'\0');
      if (!s.empty()) memcpy(&s[0], data, s.size() * 4);
      Exercise(string_view(std::move(s)));
      break;
    }
  }
  return 0;
}
