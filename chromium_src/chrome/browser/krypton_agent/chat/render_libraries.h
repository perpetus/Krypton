#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_LIBRARIES_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_LIBRARIES_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/lru_cache.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"

class GURL;

namespace base {
class RefCountedString;
}

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace krypton_agent {

// Libraries that a drawing takes from a public library host. A drawing has no
// network of its own: the browser gets the file for it, without cookies or a
// referrer. Only a given version of a package that a drawing or one of its
// libraries names is available, so that a script can't send anything away in
// an address that it makes up.
class RenderLibraries {
 public:
  using Reply =
      base::OnceCallback<void(scoped_refptr<base::RefCountedString> body)>;

  explicit RenderLibraries(
      scoped_refptr<network::SharedURLLoaderFactory> factory);
  ~RenderLibraries();

  RenderLibraries(const RenderLibraries&) = delete;
  RenderLibraries& operator=(const RenderLibraries&) = delete;

  // Lets the drawing ask the browser for the libraries that it names by their
  // public address.
  static std::string UseBrowser(std::string html);

  // Whether `path` of the drawings' origin belongs to a library.
  static bool Handles(std::string_view path);
  static std::string_view MimeType(std::string_view path);

  // Remembers the packages that the source of a drawing names.
  void Learn(std::string_view text);

  // Loads the file `path` of such a package. The body is null where that isn't
  // allowed or didn't work.
  void Load(std::string_view path, Reply reply);

 private:
  struct Request;

  void OnLoaded(std::string path, std::optional<std::string> body);

  const scoped_refptr<network::SharedURLLoaderFactory> factory_;
  // How many files of each package were fetched.
  std::map<std::string, int> packages_;
  std::map<std::string, std::unique_ptr<Request>> requests_;
  base::LRUCache<std::string, scoped_refptr<base::RefCountedString>> files_;
  base::WeakPtrFactory<RenderLibraries> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_LIBRARIES_H_
