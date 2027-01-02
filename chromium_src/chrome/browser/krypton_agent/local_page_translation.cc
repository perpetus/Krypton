#include "chrome/browser/krypton_agent/local_page_translation.h"

#include "components/translate/core/browser/translation_provider.h"

namespace krypton_agent {

bool CanTranslateLocally() {
  const auto* local = translate::GetTranslationProvider();
  return local && !local->SendsTextOffDevice() && local->IsAvailable();
}

}  // namespace krypton_agent
