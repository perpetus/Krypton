#include <algorithm>
#include <utility>

#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace krypton_agent {

// Loads pictures that the chat found on pages, without the user's sign-ins.
void AgentSession::ResolvePictures(std::string call_id,
                                   std::vector<int> numbers,
                                   PicturesReady completion) {
  std::ranges::sort(numbers);
  numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
  if (numbers.empty() || Check(Step::kReadLinked) != Permission::kAllow) {
    std::move(completion).Run({});
    return;
  }
  const auto factory = profile()
                           .GetDefaultStoragePartition()
                           ->GetURLLoaderFactoryForBrowserProcess();
  pictures_ready_ = std::move(completion);
  for (const int number : numbers) {
    const auto* record = pictures_.Find(number);
    const auto* source = record ? sources_.Find(record->source) : nullptr;
    if (!source) {
      continue;
    }
    auto load = std::make_unique<PictureFetch>(*service_, factory);
    load->Start(record->address, url::Origin::Create(source->destination),
                base::BindOnce(&AgentSession::OnPictureResolved,
                               weak_factory_.GetWeakPtr(), call_id, number));
    picture_loads_.emplace(number, std::move(load));
  }
  if (picture_loads_.empty()) {
    std::move(pictures_ready_).Run({});
  }
}

void AgentSession::OnPictureResolved(std::string call_id,
                                     int number,
                                     std::string data_url) {
  if (!HasCall(call_id) || !picture_loads_.erase(number)) {
    return;
  }
  if (!data_url.empty()) {
    picture_output_.emplace(number, std::move(data_url));
  }
  if (picture_loads_.empty()) {
    std::move(pictures_ready_).Run(std::exchange(picture_output_, {}));
  }
}

}  // namespace krypton_agent
