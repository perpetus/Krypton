// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/url_cleaning.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "chrome/browser/ui/krypton_ui/url_cleaning_rules.inc"
#include "third_party/re2/src/re2/re2.h"

namespace krypton_ui {
namespace {

using Pattern = std::unique_ptr<re2::RE2>;
using Patterns = std::vector<Pattern>;

Pattern Compile(std::string_view source,
                std::string_view provider,
                std::string_view field,
                size_t index) {
  re2::RE2::Options options;
  options.set_case_sensitive(false);
  options.set_log_errors(false);
  auto pattern = std::make_unique<re2::RE2>(source, options);
  if (!pattern->ok()) {
    LOG(WARNING) << "Skipped URL rule " << provider << '/' << field << '['
                 << index << "]: " << pattern->error();
    return nullptr;
  }
  return pattern;
}

void AppendPatterns(Patterns& patterns,
                    const base::DictValue& dict,
                    std::string_view provider,
                    std::string_view field) {
  if (const auto* entries = dict.FindList(field)) {
    for (size_t i = 0; i < entries->size(); ++i) {
      const auto* source = (*entries)[i].GetIfString();
      if (source) {
        if (auto pattern = Compile(*source, provider, field, i)) {
          patterns.push_back(std::move(pattern));
        }
      }
    }
  }
}

struct Provider {
  Pattern url;
  Patterns exceptions;
  Patterns parameters;
  Patterns raw;
  Patterns redirects;

  bool Matches(std::string_view input) const {
    return re2::RE2::PartialMatch(input, *url) &&
           std::ranges::none_of(exceptions, [&](const Pattern& exception) {
             return re2::RE2::PartialMatch(input, *exception);
           });
  }
};

std::vector<Provider> LoadRules() {
  std::string text;
  for (const auto chunk : kRuleChunks) {
    text += chunk;
  }
  const auto doc = base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  const auto* providers = doc ? doc->FindDict("providers") : nullptr;
  if (!providers) {
    LOG(ERROR) << "Could not read the bundled URL rules.";
    return {};
  }
  std::vector<Provider> rules;
  for (const auto name : kProviderOrder) {
    const auto* dict = providers->FindDict(name);
    const auto* source = dict ? dict->FindString("urlPattern") : nullptr;
    if (!source) {
      continue;
    }
    Provider provider;
    provider.url = Compile(*source, name, "urlPattern", 0);
    if (!provider.url) {
      continue;
    }
    AppendPatterns(provider.exceptions, *dict, name, "exceptions");
    const auto* exceptions = dict->FindList("exceptions");
    if (exceptions && exceptions->size() != provider.exceptions.size()) {
      // Applying a rule without its exception could break functional URLs.
      continue;
    }
    AppendPatterns(provider.parameters, *dict, name, "rules");
    AppendPatterns(provider.parameters, *dict, name, "referralMarketing");
    AppendPatterns(provider.raw, *dict, name, "rawRules");
    AppendPatterns(provider.redirects, *dict, name, "redirections");
    rules.push_back(std::move(provider));
  }
  return rules;
}

GURL DecodeRedirect(std::string value) {
  // A legacy capture can be wrapped in multiple layers of percent encoding.
  for (;;) {
    if (value.empty() || !base::IsStringUTF8(value) ||
        std::ranges::any_of(
            value, [](unsigned char c) { return c < 0x20 || c == 0x7f; })) {
      return {};
    }
    auto decoded = base::UnescapeBinaryURLComponent(value);
    if (decoded == value) {
      break;
    }
    if (!base::IsStringUTF8(decoded)) {
      // Some legacy redirects escape a bare query containing literal %FF.
      // Recover its separators without interpreting the invalid UTF-8 byte.
      static const base::NoDestructor<re2::RE2> kBareQuery(
          R"((?i)^(https?://[^%/?#\\]+)%3F([a-z\d_.~-]+%FF)%26([a-z\d_.~-]+)%3D([a-z\d_.~-]+)$)");
      if (!re2::RE2::Replace(&value, *kBareQuery, R"(\1?\2&\3=\4)")) {
        return {};
      }
      break;
    }
    value = std::move(decoded);
  }
  if (value.starts_with("//")) {
    value.insert(0, "http:");
  } else if (value.front() == '/' || value.front() == '\\') {
    return {};
  } else if (!base::StartsWith(value, "http://",
                               base::CompareCase::INSENSITIVE_ASCII) &&
             !base::StartsWith(value, "https://",
                               base::CompareCase::INSENSITIVE_ASCII)) {
    static const base::NoDestructor<re2::RE2> kNonTarget(
        R"((?i)^(?:[a-z][a-z\d+.-]*:[/\\]{2}|(?:https?|about|blob|data|file|ftp|geo|javascript|mailto|sms|tel|urn|ws|wss):|https?(?:-[^/?#\\]*)?$))");
    if (re2::RE2::PartialMatch(value, *kNonTarget)) {
      return {};
    }
    value.insert(0, "http://");
  }
  GURL target(value);
  return target.SchemeIsHTTPOrHTTPS() && target.is_valid() ? target : GURL();
}

std::optional<std::string> FilterComponent(std::string_view component,
                                           const Patterns& patterns) {
  auto fields = base::SplitStringPiece(component, "&", base::KEEP_WHITESPACE,
                                       base::SPLIT_WANT_ALL);
  if (!std::erase_if(fields, [&](std::string_view field) {
        const auto raw_key = field.substr(0, field.find('='));
        const auto key = base::UnescapeBinaryURLComponent(
            raw_key, base::UnescapeRule::REPLACE_PLUS_WITH_SPACE);
        return std::ranges::any_of(patterns, [&](const Pattern& pattern) {
          return re2::RE2::FullMatch(raw_key, *pattern) ||
                 (key != raw_key && re2::RE2::FullMatch(key, *pattern));
        });
      })) {
    return std::nullopt;
  }
  return base::JoinString(fields, "&");
}

GURL ParseAndFilter(GURL url, const Provider& provider) {
  if (!provider.raw.empty()) {
    std::string text = url.spec();
    for (const auto& rule : provider.raw) {
      re2::RE2::GlobalReplace(&text, *rule, "");
    }
    if (text != url.spec()) {
      GURL rewritten(text);
      if (rewritten.is_valid() && rewritten.SchemeIsHTTPOrHTTPS()) {
        url = std::move(rewritten);
      }
    }
  }
  if (provider.parameters.empty()) {
    return url;
  }
  GURL::Replacements replace;
  const auto query = url.has_query()
                         ? FilterComponent(url.query(), provider.parameters)
                         : std::nullopt;
  const auto ref = url.has_ref()
                       ? FilterComponent(url.ref(), provider.parameters)
                       : std::nullopt;
  if (query) {
    if (query->empty()) {
      replace.ClearQuery();
    } else {
      replace.SetQueryStr(*query);
    }
  }
  if (ref) {
    if (ref->empty()) {
      replace.ClearRef();
    } else {
      replace.SetRefStr(*ref);
    }
  }
  return query || ref ? url.ReplaceComponents(replace) : url;
}

}  // namespace

GURL CleanPageLink(GURL url) {
  static const base::NoDestructor<std::vector<Provider>> rules(LoadRules());
  std::set<GURL> visited;
  // Restart provider matching after unwrapping a link. Bound nested wrappers
  // on the clipboard path, and stop on repeated URLs.
  for (unsigned depth = 0; depth < 16 && visited.insert(url).second; ++depth) {
    bool redirected = false;
    for (const auto& provider : *rules) {
      if (!provider.Matches(url.spec())) {
        continue;
      }
      for (const auto& rule : provider.redirects) {
        std::string capture;
        if (re2::RE2::PartialMatch(url.spec(), *rule, &capture)) {
          auto target = DecodeRedirect(std::move(capture));
          if (target.is_valid() && !visited.contains(target)) {
            url = std::move(target);
            redirected = true;
            break;
          }
        }
      }
      if (redirected) {
        break;
      }
      url = ParseAndFilter(std::move(url), provider);
    }
    if (!redirected) {
      break;
    }
  }
  GURL::Replacements replace;
  replace.ClearUsername();
  replace.ClearPassword();
  return url.ReplaceComponents(replace);
}

}  // namespace krypton_ui
