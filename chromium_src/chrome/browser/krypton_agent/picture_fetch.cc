#include "chrome/browser/krypton_agent/picture_fetch.h"

#include <algorithm>
#include <utility>

#include "base/base64.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/actor/actor_task.h"
#include "chrome/browser/actor/enterprise_policy_checker.h"
#include "chrome/browser/actor/execution_engine.h"
#include "chrome/browser/actor/site_policy.h"
#include "components/actor/core/task_source_info.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/geometry/size.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaxDownload = 2 * 1024 * 1024;
constexpr size_t kMaxDecoded = 4 * 1024 * 1024;
constexpr size_t kMaxEncoded = 32 * 1024;

constexpr auto kTraffic =
    net::DefineNetworkTrafficAnnotation("krypton_agent_render_picture",
                                        R"(
      semantics {
        sender: "Krypton answer picture"
        description: "Retrieve an image already observed on a page read by the "
                     "user's opted-in browser agent."
        trigger: "The agent selects a browser-issued picture number for a visual answer."
        data: "The observed HTTP or HTTPS image URL. No cookies, referrer, or credentials."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "Turn off visual answers or agent navigation in Krypton settings."
        policy_exception_justification: "Requests use the browser agent's site policy."
      })");

std::string EncodePicture(SkBitmap pixels) {
  for (int edge : {640, 440, 300}) {
    const int largest = std::max(pixels.width(), pixels.height());
    if (largest > edge) {
      pixels = skia::ImageOperations::Resize(
          pixels, skia::ImageOperations::RESIZE_GOOD,
          std::max(1, pixels.width() * edge / largest),
          std::max(1, pixels.height() * edge / largest));
    }
    auto bytes = gfx::JPEGCodec::Encode(pixels, 77);
    if (bytes && bytes->size() <= kMaxEncoded) {
      return base::StrCat(
          {"data:image/jpeg;base64,", base::Base64Encode(*bytes)});
    }
  }
  return {};
}

}  // namespace

PictureFetch::PictureFetch(
    actor::ActorKeyedService& service,
    scoped_refptr<network::SharedURLLoaderFactory> factory)
    : service_(service.GetWeakPtr()), factory_(std::move(factory)) {
  task_ = service.CreateTaskWithOptions(
      actor::TaskSourceInfo(actor::TaskSourceInfo::Client::kKrypton,
                            "krypton-picture"),
      actor::GetNullEnterprisePolicyChecker(), nullptr, gate_.GetWeakPtr(),
      &ui_);
}

PictureFetch::~PictureFetch() {
  weak_factory_.InvalidateWeakPtrs();
  if (service_ && service_->GetTask(task_)) {
    service_->StopTask(task_, actor::ActorTask::StoppedReason::kTaskComplete);
  }
}

void PictureFetch::Start(GURL address, url::Origin source, Reply reply) {
  reply_ = base::BindPostTaskToCurrentDefault(std::move(reply));
  auto* task = service_ ? service_->GetTask(task_) : nullptr;
  if (!task || !factory_ || !ConfirmationGate::IsWebNavigation(address)) {
    Finish({});
    return;
  }
  timeout_.Start(FROM_HERE, base::Seconds(5),
                 base::BindOnce(&PictureFetch::Finish,
                                weak_factory_.GetWeakPtr(), std::string()));
  const GURL request = address;
  task->GetExecutionEngine().IsAcceptableNavigationDestination(
      request,
      base::BindOnce(&PictureFetch::OnRequestPolicy, weak_factory_.GetWeakPtr(),
                     std::move(address), std::move(source)));
}

void PictureFetch::OnRequestPolicy(GURL address,
                                   url::Origin source,
                                   actor::MayActOnUrlBlockReason decision) {
  auto* task = service_ ? service_->GetTask(task_) : nullptr;
  if (!task || decision != actor::MayActOnUrlBlockReason::kAllowed) {
    Finish({});
    return;
  }
  const GURL request = address;
  task->GetExecutionEngine().CheckKryptonPictureAddress(
      source, request,
      base::BindOnce(&PictureFetch::Fetch, weak_factory_.GetWeakPtr(),
                     std::move(address)));
}

void PictureFetch::Fetch(GURL address, bool allowed) {
  if (!allowed || !service_ || !service_->GetTask(task_)) {
    Finish({});
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = std::move(address);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->redirect_mode = network::mojom::RedirectMode::kError;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  request->do_not_prompt_for_login = true;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request), kTraffic);
  loader_->DownloadToString(
      factory_.get(),
      base::BindOnce(&PictureFetch::OnFetched, weak_factory_.GetWeakPtr()),
      kMaxDownload);
}

void PictureFetch::OnFetched(std::optional<std::string> data) {
  const auto* response = loader_->ResponseInfo();
  const bool image = response && response->mime_type.starts_with("image/") &&
                     response->mime_type != "image/svg+xml";
  loader_.reset();
  if (!data || data->empty() || !image) {
    Finish({});
    return;
  }
  data_decoder::DecodeImageIsolated(
      base::as_byte_span(*data), data_decoder::mojom::ImageCodec::kDefault,
      /*shrink_to_fit=*/true, kMaxDecoded, gfx::Size(),
      base::BindOnce(&PictureFetch::OnDecoded, weak_factory_.GetWeakPtr()));
}

void PictureFetch::OnDecoded(const SkBitmap& pixels) {
  if (pixels.drawsNothing() ||
      !base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, base::BindOnce(&EncodePicture, pixels),
          base::BindOnce(&PictureFetch::Finish, weak_factory_.GetWeakPtr()))) {
    Finish({});
  }
}

void PictureFetch::Finish(std::string data_url) {
  weak_factory_.InvalidateWeakPtrs();
  timeout_.Stop();
  loader_.reset();
  if (reply_) {
    std::move(reply_).Run(std::move(data_url));
  }
}

}  // namespace krypton_agent
