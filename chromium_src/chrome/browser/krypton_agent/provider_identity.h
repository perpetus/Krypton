#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROVIDER_IDENTITY_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROVIDER_IDENTITY_H_

#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include "base/win/sid.h"
#endif

namespace krypton_agent {

// What the system calls a provider's sandbox, to recognise its processes by.
#if BUILDFLAG(IS_WIN)
using ProviderIdentity = base::win::Sid;
#else
struct ProviderIdentity {
  ProviderIdentity Clone() const { return {}; }
};
#endif

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROVIDER_IDENTITY_H_
