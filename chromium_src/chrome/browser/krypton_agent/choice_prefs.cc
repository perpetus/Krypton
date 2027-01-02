#include "chrome/browser/krypton_agent/choice_prefs.h"

#include <string_view>
#include <utility>

#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/programs/program_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaxProviders = 16;
constexpr size_t kMaxModels = 64;
constexpr size_t kMaxChoices = 16;
constexpr size_t kMaxTextBytes = 256;
constexpr size_t kMaxFavorites = 64;

template <typename Choice>
Choice ReadChoice(const PrefService& prefs, const char* key, Choice last) {
  const int value = prefs.GetInteger(key);
  return value >= 0 && value <= static_cast<int>(last)
             ? static_cast<Choice>(value)
             : Choice{};
}

// False when `key` is too long to keep.
bool CopyText(const base::DictValue& from,
              base::DictValue& to,
              std::string_view key) {
  if (const auto* text = from.FindString(key)) {
    if (text->size() > kMaxTextBytes) {
      return false;
    }
    to.Set(key, *text);
  }
  return true;
}

void CopyFlag(const base::DictValue& from,
              base::DictValue& to,
              std::string_view key) {
  if (const auto flag = from.FindBool(key)) {
    to.Set(key, *flag);
  }
}

// The entries of `from`'s list that `read` keeps, at most `max` of them.
template <typename Read>
base::ListValue CopyList(const base::DictValue& from,
                         std::string_view key,
                         size_t max,
                         Read read) {
  base::ListValue result;
  if (const auto* list = from.FindList(key)) {
    for (const auto& value : *list) {
      if (result.size() == max) {
        break;
      }
      if (const auto* entry = value.GetIfDict()) {
        if (auto kept = read(*entry)) {
          result.Append(std::move(*kept));
        }
      }
    }
  }
  return result;
}

std::optional<base::DictValue> KnownChoice(const base::DictValue& choice) {
  base::DictValue known;
  if (!CopyText(choice, known, "id") || !CopyText(choice, known, "name")) {
    return std::nullopt;
  }
  CopyFlag(choice, known, "default");
  return known;
}

std::optional<base::DictValue> KnownModel(const base::DictValue& model) {
  auto known = KnownChoice(model);
  const auto* reasoning = known ? model.FindDict("reasoning") : nullptr;
  base::DictValue control;
  if (reasoning && CopyText(*reasoning, control, "option")) {
    control.Set("choices",
                CopyList(*reasoning, "choices", kMaxChoices, &KnownChoice));
    known->Set("reasoning", std::move(control));
  }
  return known;
}

std::optional<base::DictValue> KnownProvider(const base::DictValue& provider) {
  base::DictValue known;
  for (const char* key :
       {"instance_id", "name", "icon", "tier", "sandbox", "sandbox_mode"}) {
    if (!CopyText(provider, known, key)) {
      return std::nullopt;
    }
  }
  for (const char* key : {"installed", "signed_in", "can_sign_in", "default",
                          "provider_side_web_access"}) {
    CopyFlag(provider, known, key);
  }
  known.Set("models", CopyList(provider, "models", kMaxModels, &KnownModel));
  return known;
}

}  // namespace

void RegisterChoicePrefs(PrefRegistrySimple* registry) {
  registry->RegisterIntegerPref(kVisualAnswers,
                                static_cast<int>(VisualAnswers::kAutomatic));
  registry->RegisterBooleanPref(kSuggestPrompts, true);
  registry->RegisterBooleanPref(kSuggestHandOver, true);
  registry->RegisterBooleanPref(kProgramAccess, false);
  RegisterProgramPrefs(registry);
  registry->RegisterIntegerPref(kNewTabStart,
                                static_cast<int>(NewTabStart::kSearch));
  registry->RegisterBooleanPref(kLastUsedChat, false);
  registry->RegisterDictionaryPref(kNextModel);
  registry->RegisterIntegerPref(kChatWidth, 0);
  registry->RegisterListPref(kFavoriteModels);
  registry->RegisterListPref(kKnownProviders);
}

VisualAnswers GetVisualAnswers(const PrefService& prefs) {
  return ReadChoice(prefs, kVisualAnswers, VisualAnswers::kOff);
}

NewTabStart GetNewTabStart(const PrefService& prefs) {
  return ReadChoice(prefs, kNewTabStart, NewTabStart::kLastUsed);
}

bool NewTabStartsWithChat(const PrefService& prefs) {
  switch (GetNewTabStart(prefs)) {
    case NewTabStart::kSearch:
      return false;
    case NewTabStart::kChat:
      return true;
    case NewTabStart::kLastUsed:
      return prefs.GetBoolean(kLastUsedChat);
  }
}

std::optional<NextModel> GetNextModel(const PrefService& prefs) {
  const auto& choice = prefs.GetDict(kNextModel);
  const auto* provider = choice.FindString("provider");
  const auto* model = choice.FindString("model");
  const auto* reasoning = choice.FindString("reasoning");
  if (!provider || provider->empty() || !model) {
    return std::nullopt;
  }
  return NextModel{*provider, *model, reasoning ? *reasoning : std::string()};
}

void SetNextModel(PrefService& prefs, const NextModel& choice) {
  prefs.SetDict(kNextModel, base::DictValue()
                                .Set("provider", choice.provider)
                                .Set("model", choice.model)
                                .Set("reasoning", choice.reasoning));
}

base::ListValue GetFavoriteModels(const PrefService& prefs,
                                  std::string_view provider) {
  base::ListValue models;
  for (const auto& value : prefs.GetList(kFavoriteModels)) {
    const auto* entry = value.GetIfDict();
    const auto* owner = entry ? entry->FindString("provider") : nullptr;
    const auto* model = entry ? entry->FindString("model") : nullptr;
    if (owner && model && *owner == provider) {
      models.Append(*model);
    }
  }
  return models;
}

bool SetFavoriteModel(PrefService& prefs,
                      std::string_view provider,
                      std::string_view model,
                      bool favorite) {
  const auto entry =
      base::DictValue().Set("provider", provider).Set("model", model);
  auto favorites = prefs.GetList(kFavoriteModels).Clone();
  if (!favorite) {
    favorites.EraseValue(base::Value(entry.Clone()));
  } else if (!favorites.contains(entry)) {
    if (favorites.size() >= kMaxFavorites) {
      return false;
    }
    favorites.Append(entry.Clone());
  }
  prefs.SetList(kFavoriteModels, std::move(favorites));
  return true;
}

void RememberProviders(PrefService& prefs, const base::ListValue& providers) {
  base::ListValue known;
  for (const auto& value : providers) {
    if (known.size() == kMaxProviders) {
      break;
    }
    if (const auto* provider = value.GetIfDict()) {
      if (auto kept = KnownProvider(*provider)) {
        known.Append(std::move(*kept));
      }
    }
  }
  prefs.SetList(kKnownProviders, std::move(known));
}

void ForgetChoices(PrefService& prefs) {
  for (const char* key : {kNextModel, kFavoriteModels, kKnownProviders,
                          kLastUsedChat, kProgramAccess, kPermissionLevel,
                          kAllowedPrograms, kWorkFolder, kProgramTools}) {
    prefs.ClearPref(key);
  }
}

}  // namespace krypton_agent
