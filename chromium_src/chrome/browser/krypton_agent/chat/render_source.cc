#include "chrome/browser/krypton_agent/chat/render_source.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/strings/strcat.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/chat/render_kit_assets.h"
#include "chrome/browser/krypton_agent/chat/render_libraries.h"
#include "chrome/browser/krypton_agent/isolated_network.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/krypton_agent_partition.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "third_party/zlib/google/compression_utils.h"
#include "url/gurl.h"

namespace krypton_agent {
namespace {

constexpr std::string_view kKitLibraries = "kit/1/lib/";

const chat_assets::KitAsset* KitAsset(std::string_view path) {
  const auto* entry = std::ranges::find(chat_assets::kKitAssets, path,
                                        &chat_assets::KitAsset::path);
  return entry == std::end(chat_assets::kKitAssets) ? nullptr : entry;
}

// Older drawings name the kit's libraries with their version.
std::string WithoutVersion(std::string path) {
  const size_t version =
      path.starts_with(kKitLibraries) ? path.find('@') : std::string::npos;
  const size_t end =
      version == std::string::npos ? version : path.find('/', version);
  if (end != std::string::npos) {
    path.erase(version, end - version);
  }
  return path;
}

class RenderSource final : public content::URLDataSource {
 public:
  explicit RenderSource(Profile& profile)
      : libraries_(profile.GetDefaultStoragePartition()
                       ->GetURLLoaderFactoryForBrowserProcess()) {}

  std::string GetSource() override { return kAgentRenderOrigin; }
  std::string GetMimeType(const GURL& url) override {
    const auto path = URLToRequestPath(url);
    if (RenderLibraries::Handles(path)) {
      return std::string(RenderLibraries::MimeType(path));
    }
    if (!path.starts_with("kit/")) {
      return "text/html";
    }
    if (path.ends_with(".css")) {
      return "text/css";
    }
    if (path.ends_with(".js") || path.ends_with(".mjs")) {
      return "application/javascript";
    }
    return "text/plain";
  }
  bool ShouldServeMimeTypeAsContentTypeHeader() override { return true; }
  std::string GetAccessControlAllowOriginForOrigin(
      const std::string& origin) override {
    // Module imports from the sandbox have an opaque origin. Only the kit and
    // libraries can be requested as subresources under the render's CSP.
    return origin == "null" ? "*" : "";
  }
  bool AllowCaching() override { return false; }
  bool ShouldReplaceExistingSource() override { return false; }
  bool ShouldDenyXFrameOptions() override { return false; }

  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& getter,
                        GotDataCallback callback) override {
    auto* contents = getter.Run();
    auto* frame = contents ? contents->GetPrimaryMainFrame() : nullptr;
    if (!frame || !IsProductionAgentEnabled() ||
        !content::IsKryptonAgentPartition(frame->GetStoragePartition())) {
      std::move(callback).Run(nullptr);
      return;
    }
    if (const auto* html = FindIsolatedRender(*contents, url)) {
      libraries_.Learn(*html);
      std::move(callback).Run(
          base::MakeRefCounted<base::RefCountedString>(*html));
      return;
    }
    const auto path = WithoutVersion(URLToRequestPath(url));
    if (url.has_query() || url.has_ref()) {
      std::move(callback).Run(nullptr);
    } else if (RenderLibraries::Handles(path)) {
      libraries_.Load(path, base::BindOnce(
                                [](GotDataCallback callback,
                                   scoped_refptr<base::RefCountedString> body) {
                                  std::move(callback).Run(std::move(body));
                                },
                                std::move(callback)));
    } else {
      std::move(callback).Run(KitFile(path));
    }
  }

  std::string GetContentSecurityPolicy(
      network::mojom::CSPDirectiveName directive) override {
    using Directive = network::mojom::CSPDirectiveName;
    // All of it comes from the browser. A drawing never reaches the network.
    constexpr std::string_view kFiles =
        "chrome-untrusted://krypton-agent-render/kit/ "
        "chrome-untrusted://krypton-agent-render/npm/ "
        "chrome-untrusted://krypton-agent-render/cdnjs/ "
        "chrome-untrusted://krypton-agent-render/unpkg/;";
    switch (directive) {
      case Directive::DefaultSrc:
        return "default-src 'none'; sandbox allow-scripts; "
               "frame-ancestors chrome-untrusted://krypton-agent-chat;";
      case Directive::ScriptSrc:
        return base::StrCat({"script-src 'unsafe-inline' ", kFiles});
      case Directive::StyleSrc:
        return base::StrCat({"style-src 'unsafe-inline' ", kFiles});
      case Directive::ImgSrc:
        return base::StrCat({"img-src data: blob: ", kFiles});
      case Directive::FontSrc:
        return base::StrCat({"font-src data: blob: ", kFiles});
      case Directive::ConnectSrc:
        return base::StrCat({"connect-src ", kFiles});
      case Directive::FormAction:
        return "form-action 'none';";
      case Directive::BaseURI:
        return "base-uri 'none';";
      default:
        return {};
    }
  }

 private:
  scoped_refptr<base::RefCountedString> KitFile(const std::string& path) {
    const auto* asset = KitAsset(path);
    if (!asset) {
      return nullptr;
    }
    auto& body = kit_cache_[path];
    std::string decoded;
    if (!body && compression::GzipUncompress(asset->gzip, &decoded)) {
      body = base::MakeRefCounted<base::RefCountedString>(std::move(decoded));
    }
    return body;
  }

  base::flat_map<std::string, scoped_refptr<base::RefCountedString>> kit_cache_;
  RenderLibraries libraries_;
};

}  // namespace

void AddRenderSource(Profile& profile) {
  content::URLDataSource::Add(&profile,
                              std::make_unique<RenderSource>(profile));
}

std::optional<std::string> GetHtmlGuide(std::string_view topic) {
  const auto* asset = KitAsset(base::StrCat({"kit/1/guides/", topic, ".md"}));
  std::string guide;
  if (!asset || !compression::GzipUncompress(asset->gzip, &guide)) {
    return std::nullopt;
  }
  return guide;
}

}  // namespace krypton_agent
