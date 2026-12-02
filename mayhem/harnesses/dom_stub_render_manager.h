// A RenderManager that renders nothing: the DOM, diff and layout code run for
// real, the platform renderer is replaced by no-ops.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "dom/render_manager.h"
#include "dom/root_node.h"

namespace mayhem {
class NullRenderManager : public hippy::dom::RenderManager {
 public:
  NullRenderManager() : RenderManager("mayhem-null") {}
  using RootNode = hippy::dom::RootNode;
  using DomNode = hippy::dom::DomNode;
  void CreateRenderNode(std::weak_ptr<RootNode>, std::vector<std::shared_ptr<DomNode>>&& n) override { created += n.size(); }
  void UpdateRenderNode(std::weak_ptr<RootNode>, std::vector<std::shared_ptr<DomNode>>&& n) override { updated += n.size(); }
  void MoveRenderNode(std::weak_ptr<RootNode>, std::vector<std::shared_ptr<DomNode>>&&) override {}
  void DeleteRenderNode(std::weak_ptr<RootNode>, std::vector<std::shared_ptr<DomNode>>&& n) override { deleted += n.size(); }
  void UpdateLayout(std::weak_ptr<RootNode>, const std::vector<std::shared_ptr<DomNode>>& n) override { layouts += n.size(); }
  void MoveRenderNode(std::weak_ptr<RootNode>, std::vector<int32_t>&&, int32_t, int32_t, int32_t) override {}
  void EndBatch(std::weak_ptr<RootNode>) override {}
  void BeforeLayout(std::weak_ptr<RootNode>) override {}
  void AfterLayout(std::weak_ptr<RootNode>) override {}
  void AddEventListener(std::weak_ptr<RootNode>, std::weak_ptr<DomNode>, const std::string&) override {}
  void RemoveEventListener(std::weak_ptr<RootNode>, std::weak_ptr<DomNode>, const std::string&) override {}
  void CallFunction(std::weak_ptr<RootNode>, std::weak_ptr<DomNode>, const std::string&,
                    const hippy::dom::DomArgument&, uint32_t) override {}
  size_t created = 0, updated = 0, deleted = 0, layouts = 0;
};
}  // namespace mayhem
