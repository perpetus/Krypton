#ifndef CHROME_BROWSER_KRYPTON_AGENT_PICTURE_FETCH_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PICTURE_FETCH_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/krypton_agent/confirmation_gate.h"
#include "chrome/browser/krypton_agent/ui_state_manager.h"
#include "components/actor/core/task_id.h"
#include "url/gurl.h"
#include "url/origin.h"

class SkBitmap;

namespace actor {
class ActorKeyedService;
enum class MayActOnUrlBlockReason;
}  // namespace actor

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace krypton_agent {

class PictureFetch {
 public:
  using Reply = base::OnceCallback<void(std::string)>;
  PictureFetch(actor::ActorKeyedService& service,
               scoped_refptr<network::SharedURLLoaderFactory> factory);
  ~PictureFetch();

  void Start(GURL address, url::Origin source, Reply reply);

 private:
  void OnRequestPolicy(GURL address,
                       url::Origin source,
                       actor::MayActOnUrlBlockReason decision);
  void Fetch(GURL address, bool allowed);
  void OnFetched(std::optional<std::string> data);
  void OnDecoded(const SkBitmap& pixels);
  void Finish(std::string data_url);

  const base::WeakPtr<actor::ActorKeyedService> service_;
  scoped_refptr<network::SharedURLLoaderFactory> factory_;
  ConfirmationGate gate_;
  UiStateManager ui_;
  actor::TaskId task_;
  Reply reply_;
  base::OneShotTimer timeout_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<PictureFetch> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PICTURE_FETCH_H_
