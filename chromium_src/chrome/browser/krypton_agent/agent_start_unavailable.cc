#include <utility>

#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "chrome/browser/krypton_agent/sidecar_process.h"
#include "chrome/browser/krypton_agent/tool_pipe.h"

// Stands in for launch_authorization.cc, sidecar_process.cc and tool_pipe.cc on
// systems that have no assistant programs. Nothing can start there, and the
// callers already handle that.
namespace krypton_agent {

bool GetLocalAppData(base::FilePath* path) {
  return false;
}

std::string_view IsolationName(ProviderIsolation isolation) {
  return {};
}

bool PrepareAgentPrivateDirectories(const base::FilePath& local_app_data) {
  return false;
}

bool IsLocalProviderUsageDatabase(std::string_view path) {
  return false;
}

std::optional<ProviderSandbox> PrepareProviderSandbox(
    ProviderProgram program,
    std::string_view profile_token,
    std::string_view provider_instance,
    ProviderIsolation isolation,
    std::string_view* failure) {
  return std::nullopt;
}

void RemoveProviderSandboxes(std::string_view profile_token) {}

void ReconcileProviderSandboxes(const base::FilePath& local_app_data,
                                std::string_view profile_token,
                                const std::vector<std::string>& instances,
                                base::ListValue* diagnostics) {}

bool RemoveAllProviderSandboxes(const base::FilePath& local_app_data) {
  return false;
}

class SidecarProcess::State : public base::RefCountedThreadSafe<State> {
 private:
  friend class base::RefCountedThreadSafe<State>;
  ~State() = default;
};

// static
std::unique_ptr<SidecarProcess> SidecarProcess::Start(
    const base::FilePath& path,
    const ComponentPin& pin,
    std::optional<ProviderSandbox> sandbox,
    Message on_message,
    Closed on_closed,
    Ready on_ready) {
  return nullptr;
}

SidecarProcess::SidecarProcess(scoped_refptr<State> state)
    : state_(std::move(state)) {}
SidecarProcess::~SidecarProcess() = default;

bool SidecarProcess::Send(base::DictValue message) {
  return false;
}

bool SidecarProcess::AuthorizeProviders(
    std::string profile_token,
    std::vector<std::string> instances,
    std::vector<ProviderLaunchRequest> requests,
    Ready done) {
  return false;
}

class ToolPipe::State : public base::RefCountedThreadSafe<State> {
 private:
  friend class base::RefCountedThreadSafe<State>;
  ~State() = default;
};

// static
std::unique_ptr<ToolPipe> ToolPipe::Start(Handler handler) {
  return nullptr;
}

// static
std::unique_ptr<ToolPipe> ToolPipe::StartVerified(
    Handler handler,
    const base::FilePath& relay,
    const ComponentPin& pin,
    const std::optional<ProviderIdentity>& app_container,
    Ready ready,
    ReportDecision report_decision,
    bool job_only) {
  return nullptr;
}

ToolPipe::ToolPipe(scoped_refptr<State> state) : state_(std::move(state)) {}
ToolPipe::~ToolPipe() = default;

}  // namespace krypton_agent
