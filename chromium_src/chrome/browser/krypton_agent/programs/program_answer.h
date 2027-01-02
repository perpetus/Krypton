#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_ANSWER_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_ANSWER_H_

namespace krypton_agent {

// What the user says when a program asks to use the browser.
enum class ProgramAnswer { kDeny, kAllow, kAlwaysAllow };

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_ANSWER_H_
