// Fuzz hippy::devtools::DomainDispatch::ReceiveDataFromFrontend: the entry point for
// raw CDP / TDF JSON messages from the devtools frontend socket (tunnel_service.cc
// HandleReceiveData). The dispatcher is wired the way DevtoolsBackendService does
// it for the Hippy framework (default + JS-debugger domains) with an empty
// DataProvider, i.e. no host adapters registered. The input is split on '\n' into
// up to kMaxMessages frontend messages, so a sequence (e.g. enable, then a query)
// reaches the per-domain state. Everything is rebuilt per input.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "api/devtools_data_channel.h"
#include "api/devtools_data_provider.h"
#include "api/devtools_notification_center.h"
#include "footstone/worker_manager.h"
#include "module/domain_dispatch.h"

namespace {
constexpr size_t kMaxMessages = 16;

// The Page and TDFInspector domains' FramePollModel creates a task runner on this manager
// and removes it when the domain is destroyed (every input). The manager's worker is
// stopped (joined) right away, so posted poll tasks (a 2 s screen-refresh loop that
// does nothing without a ScreenAdapter) never run: each input is handled on this thread
// only, deterministically. With a live worker thread, Worker::GetNextTask walks
// running_group_list_ unlocked while WorkerManager::RemoveTaskRunner erases from it, a
// footstone race that fires on arbitrary inputs (seen locally as a heap-use-after-free
// in worker.cc:382), independent of the CDP message under test.
std::shared_ptr<footstone::WorkerManager> Workers() {
  static auto wm = [] {
    auto m = std::make_shared<footstone::WorkerManager>(1);
    m->Terminate();
    return m;
  }();
  return wm;
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  using namespace hippy::devtools;
  auto channel = std::make_shared<DataChannel>(std::make_shared<DataProvider>(),
                                               std::make_shared<NotificationCenter>());
  auto dispatch = std::make_shared<DomainDispatch>(channel, Workers());
  volatile size_t sink = 0;
  dispatch->SetResponseHandler([&sink](const std::string rsp) { sink = sink + rsp.size(); });
  dispatch->RegisterDefaultDomainListener();
  dispatch->RegisterJSDebuggerDomainListener();

  const char* p = reinterpret_cast<const char*>(data);
  const char* end = p + size;
  for (size_t n = 0; n < kMaxMessages && p <= end; n++) {
    const char* nl = p;
    while (nl < end && *nl != '\n') nl++;
    dispatch->ReceiveDataFromFrontend(std::string(p, nl));
    p = nl + 1;
  }
  dispatch->ClearDomainHandler();
  return 0;
}
