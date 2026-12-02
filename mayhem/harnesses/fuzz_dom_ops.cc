// Fuzz the DOM tree: a footstone-serialized list of DOM operations (what the
// JS bundle drives through the bridge: create/update/move/delete nodes with
// style/prop maps, incl. animation ids), applied to a RootNode, then diffed,
// laid out with Taitank and flushed to a no-op RenderManager.
//
// Input: footstone/V8 value = array of ops; each op is an array
//   [op, id, pid, index, viewName, {style}, {ext}, refId, relativeToRef]
//   op: 0 create, 1 update, 2 move, 3 delete, 4 set root size + flush.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "dom/dom_node.h"
#include "dom/root_node.h"
#include "footstone/deserializer.h"
#include "footstone/hippy_value.h"
#include "dom_stub_render_manager.h"

using footstone::value::Deserializer;
using footstone::value::HippyValue;
using hippy::dom::DiffInfo;
using hippy::dom::DomInfo;
using hippy::dom::DomNode;
using hippy::dom::RefInfo;
using hippy::dom::RootNode;

namespace {
constexpr uint32_t kRootId = 1;
constexpr size_t kMaxOps = 64;
// Each op 4 runs a full diff + Taitank layout + render flush; cap it for throughput.
constexpr size_t kMaxFlushes = 4;

int64_t Num(const std::vector<HippyValue>& a, size_t i, int64_t dflt) {
  if (i >= a.size()) return dflt;
  const HippyValue& v = a[i];
  if (v.IsInt32()) return v.ToInt32Checked();
  if (v.IsUInt32()) return v.ToUint32Checked();
  if (v.IsDouble()) {
    double d = v.ToDoubleChecked();
    if (d >= -2147483648.0 && d <= 4294967295.0) return static_cast<int64_t>(d);
  }
  return dflt;
}

using PropMap = std::unordered_map<std::string, std::shared_ptr<HippyValue>>;
std::shared_ptr<PropMap> Map(const std::vector<HippyValue>& a, size_t i) {
  auto m = std::make_shared<PropMap>();
  if (i < a.size() && a[i].IsObject()) {
    for (const auto& kv : a[i].ToObjectChecked()) {
      (*m)[kv.first] = std::make_shared<HippyValue>(kv.second);
    }
  }
  return m;
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  Deserializer d(data, size);
  if (!d.ReadHeader()) return -1;
  HippyValue root_value;
  if (!d.ReadValue(root_value) || !root_value.IsArray()) return -1;
  const auto& ops = root_value.ToArrayChecked();

  auto render_manager = std::make_shared<mayhem::NullRenderManager>();
  auto root = std::make_shared<RootNode>(kRootId);
  root->SetRootSize(1080.f, 1920.f);
  std::weak_ptr<RootNode> weak_root = root;

  size_t n = 0, flushes = 0;
  for (const auto& opv : ops) {
    if (++n > kMaxOps) break;
    if (!opv.IsArray()) continue;
    const auto& a = opv.ToArrayChecked();
    int64_t op = Num(a, 0, -1);
    uint32_t id = static_cast<uint32_t>(Num(a, 1, 0));
    uint32_t pid = static_cast<uint32_t>(Num(a, 2, kRootId));
    int32_t index = static_cast<int32_t>(Num(a, 3, 0));
    std::string view_name = (a.size() > 4 && a[4].IsString()) ? a[4].ToStringChecked() : "View";
    std::shared_ptr<RefInfo> ref;
    if (a.size() > 8) {
      ref = std::make_shared<RefInfo>(static_cast<uint32_t>(Num(a, 7, 0)),
                                      static_cast<int32_t>(Num(a, 8, 0)));
    }
    auto make_info = [&]() {
      auto node = std::make_shared<DomNode>(id, pid, index, view_name, view_name, Map(a, 5), Map(a, 6),
                                            weak_root, root->GetLayoutEngineType(), root->GetLayoutConfig());
      std::vector<std::shared_ptr<DomInfo>> v;
      v.push_back(std::make_shared<DomInfo>(node, ref, std::make_shared<DiffInfo>(false)));
      return v;
    };
    switch (op) {
      case 0:
        if (id == kRootId || root->GetNode(id)) break;  // ids are unique per root
        root->CreateDomNodes(make_info(), (index & 1) != 0);
        break;
      case 1:
        root->UpdateDomNodes(make_info());
        break;
      case 2:
        root->MoveDomNodes(make_info());
        break;
      case 3:
        root->DeleteDomNodes(make_info());
        break;
      case 4: {
        if (++flushes > kMaxFlushes) break;
        float w = static_cast<float>(Num(a, 1, 1080) & 0xffff);
        float h = static_cast<float>(Num(a, 2, 1920) & 0xffff);
        root->SetRootSize(w, h);
        root->SyncWithRenderManager(render_manager);
        break;
      }
      default:
        break;
    }
  }
  root->SyncWithRenderManager(render_manager);
  return 0;
}
