// Known-answer self-test for the code the fuzz targets reach (footstone value
// (de)serializer, string_view transcoding, DomArgument, devtools FrameCodec and
// the DOM tree + Taitank layout). Upstream's own gtest suite under dom/src/dom/*_unittests.cc
// no longer compiles (it still uses the removed `tdf::base` namespace), so this
// is the functional oracle. Prints PASS/FAIL per check and a SUMMARY line.
//
// `selftest --emit-seeds <dir>` writes the seed inputs for the fuzz targets.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "dom/dom_argument.h"
#include "dom/dom_node.h"
#include "dom/root_node.h"
#include "footstone/deserializer.h"
#include "footstone/hippy_value.h"
#include "footstone/serializer.h"
#include "footstone/string_view.h"
#include "footstone/string_view_utils.h"
#include "tunnel/tcp/frame_codec.h"
#include "../harnesses/dom_stub_render_manager.h"

using footstone::value::Deserializer;
using footstone::value::HippyValue;
using footstone::value::Serializer;
using footstone::value::SerializerHelper;
using footstone::stringview::string_view;
using footstone::stringview::StringViewUtils;
using Bytes = std::vector<uint8_t>;

static int g_pass = 0, g_fail = 0;
static void Check(const char* name, bool ok) {
  printf("%s %s\n", ok ? "PASS" : "FAIL", name);
  (ok ? g_pass : g_fail)++;
}

static bool Decode(const Bytes& b, HippyValue& v) {
  Deserializer d(b.data(), b.size());
  return d.ReadHeader() && d.ReadValue(v);
}
static Bytes Encode(const HippyValue& v) {
  Serializer s;
  s.WriteHeader();
  s.WriteValue(v);
  auto p = s.Release();
  Bytes out(p.first, p.first + p.second);
  SerializerHelper::DestroyBuffer(p);
  return out;
}

static void TestDeserializer() {
  HippyValue v;
  Check("deser_int32", Decode({0xFF, 0x0D, 'I', 0x54}, v) && v.IsInt32() && v.ToInt32Checked() == 42);
  Check("deser_neg_int32", Decode({0xFF, 0x0D, 'I', 0x05}, v) && v.IsInt32() && v.ToInt32Checked() == -3);
  Check("deser_onebyte_string",
        Decode({0xFF, 0x0D, '"', 3, 'a', 'b', 'c'}, v) && v.IsString() && v.ToStringChecked() == "abc");
  Check("deser_utf8_string", Decode({0xFF, 0x0D, 'S', 2, 0xC3, 0xA9}, v) && v.IsString() &&
                                 v.ToStringChecked() == "\xC3\xA9");
  Check("deser_twobyte_string", Decode({0xFF, 0x0D, 'c', 4, 0xE9, 0x00, 'x', 0x00}, v) && v.IsString() &&
                                    v.ToStringChecked() == "\xC3\xA9x");
  bool ok = Decode({0xFF, 0x0D, 'o', '"', 1, 'k', 'I', 0x02, '{', 1}, v) && v.IsObject();
  Check("deser_object", ok && v.ToObjectChecked().size() == 1 && v.ToObjectChecked().at("k").ToInt32Checked() == 1);
  ok = Decode({0xFF, 0x0D, 'A', 2, 'I', 0x02, 'I', 0x04, '$', 0, 2}, v) && v.IsArray();
  Check("deser_dense_array", ok && v.ToArrayChecked().size() == 2 && v.ToArrayChecked()[1].ToInt32Checked() == 2);
  Bytes dbl = {0xFF, 0x0D, 'N', 0, 0, 0, 0, 0, 0, 0xF8, 0x3F};  // 1.5
  Check("deser_double", Decode(dbl, v) && v.IsDouble() && v.ToDoubleChecked() == 1.5);
  Check("deser_true", Decode({0xFF, 0x0D, 'T'}, v) && v.IsBoolean() && v.ToBooleanChecked());
  Check("deser_truncated_rejected", !Decode({0xFF, 0x0D, '"', 9, 'a'}, v));
  Check("deser_bad_header_rejected", !Decode({0x00, 0x0D, 'T'}, v));
}

static void TestSerializer() {
  Check("ser_int32_bytes", Encode(HippyValue(42)) == Bytes({0xFF, 0x0D, 'I', 0x54}));
  HippyValue::HippyValueObjectType obj;
  obj["name"] = HippyValue("hippy");
  obj["n"] = HippyValue(-7);
  obj["d"] = HippyValue(2.25);
  HippyValue::HippyValueArrayType arr{HippyValue(1), HippyValue("two"), HippyValue(true), HippyValue::Null()};
  obj["arr"] = HippyValue(arr);
  HippyValue src(obj);
  HippyValue back;
  bool ok = Decode(Encode(src), back);
  Check("ser_roundtrip_object", ok && back == src);
  Check("ser_roundtrip_fields", ok && back.ToObjectChecked().at("name").ToStringChecked() == "hippy" &&
                                    back.ToObjectChecked().at("d").ToDoubleChecked() == 2.25 &&
                                    back.ToObjectChecked().at("arr").ToArrayChecked().size() == 4);
}

static void TestStringView() {
  const uint8_t utf8[] = {'h', 0xC3, 0xA9, 'l', 'l', 'o'};
  string_view u8(string_view::u8string(reinterpret_cast<const string_view::char8_t_*>(utf8), sizeof(utf8)));
  string_view u16 = StringViewUtils::ConvertEncoding(u8, string_view::Encoding::Utf16);
  Check("sv_utf8_to_utf16", u16.encoding() == string_view::Encoding::Utf16 && u16.utf16_value() == u"h\u00e9llo");
  // UTF-8 <-> UTF-32 directly. (UTF-16 <-> UTF-32 goes through std::codecvt_utf16 in its default
  // big-endian mode and byte-swaps on little-endian hosts, so it is not asserted here.)
  string_view u32 = StringViewUtils::ConvertEncoding(u8, string_view::Encoding::Utf32);
  Check("sv_utf8_to_utf32", u32.utf32_value() == U"h\u00e9llo");
  string_view back = StringViewUtils::ConvertEncoding(u32, string_view::Encoding::Utf8);
  Check("sv_utf32_to_utf8",
        back.utf8_value() == string_view::u8string(reinterpret_cast<const string_view::char8_t_*>(utf8), sizeof(utf8)));
  const uint8_t emoji8[] = {0xF0, 0x9F, 0x98, 0x80};
  string_view emoji(string_view::u8string(reinterpret_cast<const string_view::char8_t_*>(emoji8), 4));
  string_view e16 = StringViewUtils::ConvertEncoding(emoji, string_view::Encoding::Utf16);
  Check("sv_surrogate_pair", e16.utf16_value().size() == 2 && e16.utf16_value()[0] == 0xD83D &&
                                 e16.utf16_value()[1] == 0xDE00);
  string_view lat("a/b/c");
  Check("sv_find_last_of", StringViewUtils::FindLastOf(lat, '/', '/', u'/', U'/') == 3);
  Check("sv_substr", StringViewUtils::SubStr(lat, 2, 3).latin1_value() == "b/c");
}

static void TestDomArgument() {
  HippyValue::HippyValueObjectType obj;
  obj["x"] = HippyValue("y");
  obj["z"] = HippyValue(3);
  HippyValue src(obj);
  std::vector<uint8_t> bson;
  bool ok = hippy::dom::DomArgument(src).ToBson(bson);
  Check("domarg_to_bson", ok && bson.size() > 2 && bson[0] == 0xFF);
  HippyValue back;
  Check("domarg_bson_to_object", hippy::dom::DomArgument(bson).ToObject(back) && back == src);
}

static void TestFrameCodec() {
  hippy::devtools::FrameCodec codec;
  Bytes frame;
  codec.SetEncodeCallback([&](void* d, int32_t n) {
    frame.assign(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + n);
  });
  char msg[] = "hello";
  codec.Encode(msg, 5, 3);
  Check("frame_encode", frame == Bytes({3, 0, 0, 0, 5, 'h', 'e', 'l', 'l', 'o'}));
  std::string got;
  int flag = -1, calls = 0;
  codec.SetDecodeCallback([&](void* d, int32_t n, uint8_t f) {
    got.assign(static_cast<char*>(d), n);
    flag = f;
    calls++;
  });
  Bytes a(frame.begin(), frame.begin() + 3), b(frame.begin() + 3, frame.end());
  codec.Decode(a.data(), static_cast<int32_t>(a.size()));
  codec.Decode(b.data(), static_cast<int32_t>(b.size()));
  Check("frame_decode_split", calls == 1 && got == "hello" && flag == 3);
}

static std::shared_ptr<hippy::dom::DomNode> MakeNode(const std::shared_ptr<hippy::dom::RootNode>& root, uint32_t id,
                                                     uint32_t pid, int32_t index,
                                                     std::unordered_map<std::string, HippyValue> style) {
  auto sm = std::make_shared<std::unordered_map<std::string, std::shared_ptr<HippyValue>>>();
  for (auto& kv : style) (*sm)[kv.first] = std::make_shared<HippyValue>(kv.second);
  auto em = std::make_shared<std::unordered_map<std::string, std::shared_ptr<HippyValue>>>();
  return std::make_shared<hippy::dom::DomNode>(id, pid, index, "View", "View", sm, em, root,
                                               root->GetLayoutEngineType(), root->GetLayoutConfig());
}

static void TestDom() {
  auto rm = std::make_shared<mayhem::NullRenderManager>();
  auto root = std::make_shared<hippy::dom::RootNode>(1);
  root->SetRootSize(100.f, 200.f);
  std::vector<std::shared_ptr<hippy::dom::DomInfo>> infos;
  infos.push_back(std::make_shared<hippy::dom::DomInfo>(
      MakeNode(root, 2, 1, 0, {{"width", HippyValue(50.0)}, {"height", HippyValue(30.0)}}), nullptr,
      std::make_shared<hippy::dom::DiffInfo>(false)));
  infos.push_back(std::make_shared<hippy::dom::DomInfo>(MakeNode(root, 3, 1, 1, {{"flex", HippyValue(1.0)}}),
                                                        nullptr, std::make_shared<hippy::dom::DiffInfo>(false)));
  root->CreateDomNodes(std::move(infos), false);
  root->SyncWithRenderManager(rm);
  Check("dom_create_two_children", root->GetChildCount() == 3 && rm->created == 2);
  auto n2 = root->GetNode(2), n3 = root->GetNode(3);
  Check("dom_layout_fixed_size",
        n2 && n2->GetLayoutResult().width == 50.f && n2->GetLayoutResult().height == 30.f);
  Check("dom_layout_flex_fill", n3 && n3->GetLayoutResult().width == 100.f &&
                                    n3->GetLayoutResult().height == 170.f && n3->GetLayoutResult().top == 30.f);
  std::vector<std::shared_ptr<hippy::dom::DomInfo>> del;
  del.push_back(std::make_shared<hippy::dom::DomInfo>(MakeNode(root, 2, 1, 0, {}), nullptr, nullptr));
  root->DeleteDomNodes(std::move(del));
  root->SyncWithRenderManager(rm);
  Check("dom_delete_relayout", rm->deleted == 1 && root->GetChildCount() == 2 && root->GetNode(2) == nullptr &&
                                   n3->GetLayoutResult().height == 200.f && n3->GetLayoutResult().top == 0.f);
}

// ---- seeds ----
static void Write(const std::string& path, const Bytes& b) {
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
static HippyValue Op(std::vector<HippyValue> v) { return HippyValue(HippyValue::HippyValueArrayType(v)); }
static HippyValue Obj(std::vector<std::pair<std::string, HippyValue>> kv) {
  HippyValue::HippyValueObjectType o;
  for (auto& p : kv) o[p.first] = p.second;
  return HippyValue(o);
}
static int EmitSeeds(const std::string& dir) {
  HippyValue empty = Obj({});
  HippyValue style1 = Obj({{"width", HippyValue(100.0)}, {"height", HippyValue(40.0)},
                           {"flexDirection", HippyValue("row")}, {"backgroundColor", HippyValue(0xff00ffu)}});
  HippyValue style2 = Obj({{"flex", HippyValue(1.0)}, {"margin", HippyValue(4.0)}, {"padding", HippyValue(2.0)},
                           {"position", HippyValue("absolute")}, {"left", HippyValue(3.0)}});
  HippyValue anim = Obj({{"transform", Op({Obj({{"translateX", Obj({{"animationId", HippyValue(7)}})}})})},
                         {"opacity", Obj({{"animationId", HippyValue(8)}})}, {"width", HippyValue(20.0)}});
  HippyValue text = Obj({{"text", HippyValue("hello")}, {"fontSize", HippyValue(14.0)}});
  HippyValue ops = Op({
      Op({HippyValue(0), HippyValue(2), HippyValue(1), HippyValue(0), HippyValue("View"), style1, empty}),
      Op({HippyValue(0), HippyValue(3), HippyValue(2), HippyValue(0), HippyValue("Text"), style2, text}),
      Op({HippyValue(0), HippyValue(4), HippyValue(2), HippyValue(1), HippyValue("Image"), anim, empty}),
      Op({HippyValue(4), HippyValue(320), HippyValue(480)}),
      Op({HippyValue(1), HippyValue(3), HippyValue(2), HippyValue(0), HippyValue("Text"), anim, empty}),
      Op({HippyValue(2), HippyValue(4), HippyValue(1), HippyValue(0), HippyValue("Image"), empty, empty,
          HippyValue(2), HippyValue(1)}),
      Op({HippyValue(3), HippyValue(3), HippyValue(2), HippyValue(0), HippyValue("Text"), empty, empty}),
  });
  Write(dir + "/fuzz_dom_ops/testsuite/ops.bin", Encode(ops));
  Write(dir + "/fuzz_dom_ops/testsuite/create_only.bin",
        Encode(Op({Op({HippyValue(0), HippyValue(2), HippyValue(1), HippyValue(0), HippyValue("View"), style1,
                       empty})})));
  HippyValue mixed = Obj({{"s", HippyValue("str\xC3\xA9")}, {"i", HippyValue(-5)}, {"u", HippyValue(70000u)},
                          {"d", HippyValue(3.5)}, {"b", HippyValue(false)}, {"n", HippyValue::Null()},
                          {"u8", HippyValue::Undefined()}, {"a", Op({HippyValue(1), Obj({{"k", HippyValue("v")}})})}});
  for (const char* t : {"fuzz_deserializer", "fuzz_dom_argument"}) {
    Write(dir + "/" + t + "/testsuite/mixed.bin", Encode(mixed));
    Write(dir + "/" + t + "/testsuite/ops.bin", Encode(ops));
    Write(dir + "/" + t + "/testsuite/twobyte.bin", Bytes({0xFF, 0x0D, 'c', 4, 0xE9, 0x00, 'x', 0x00}));
  }
  Write(dir + "/fuzz_frame_codec/testsuite/one_frame.bin", Bytes({0, 1, 0, 0, 0, 5, 'h', 'e', 'l', 'l', 'o'}));
  Write(dir + "/fuzz_frame_codec/testsuite/split_frames.bin",
        Bytes({3, 2, 0, 0, 0, 2, '{', '}', 1, 0, 0, 0, 3, 'a', 'b', 'c', 2, 0, 0, 0, 0}));
  Write(dir + "/fuzz_string_view/testsuite/latin1.bin", Bytes({0, 'a', '/', 'b', 0xE9}));
  Write(dir + "/fuzz_string_view/testsuite/utf8.bin", Bytes({1, 'h', 0xC3, 0xA9, '/', 0xF0, 0x9F, 0x98, 0x80}));
  Write(dir + "/fuzz_string_view/testsuite/utf16.bin", Bytes({2, 'a', 0, '/', 0, 0x3D, 0xD8, 0x00, 0xDE}));
  Write(dir + "/fuzz_string_view/testsuite/utf32.bin", Bytes({3, 'a', 0, 0, 0, 0x00, 0xF6, 0x01, 0x00}));
  return 0;
}

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--emit-seeds") return EmitSeeds(argv[2]);
  TestDeserializer();
  TestSerializer();
  TestStringView();
  TestDomArgument();
  TestFrameCodec();
  TestDom();
  printf("SUMMARY passed=%d failed=%d\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
