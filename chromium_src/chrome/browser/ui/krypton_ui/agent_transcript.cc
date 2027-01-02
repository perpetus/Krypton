// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_transcript.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/chat_records.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"

namespace krypton_ui {

using records::Text;

namespace {

constexpr int kDefaultDrawingHeight = 480;

std::string MessageId(std::string_view kind, int sequence) {
  return base::StrCat({kind, "-", base::NumberToString(sequence)});
}

int Height(const base::DictValue& drawing) {
  return drawing.FindInt("height").value_or(kDefaultDrawingHeight);
}

}  // namespace

AgentTranscript::AgentTranscript(Profile& profile) : profile_(profile) {}

AgentTranscript::~AgentTranscript() {
  Cancel();
}

bool AgentTranscript::Open(std::string session,
                           krypton_agent::ChatCard& card,
                           Done done) {
  Cancel();
  session_ = std::move(session);
  if (!Read(/*cursor=*/0)) {
    return false;
  }
  card_ = &card;
  sequence_ = 0;
  done_ = std::move(done);
  return true;
}

void AgentTranscript::Cancel() {
  weak_factory_.InvalidateWeakPtrs();
  entries_.clear();
  drawings_.clear();
  shown_drawings_.clear();
  reply_id_.clear();
  done_.Reset();
  card_ = nullptr;
}

bool AgentTranscript::Read(int cursor) {
  return krypton_agent::OpenAgentSavedTranscript(
      *profile_, session_, cursor,
      base::BindOnce(&AgentTranscript::OnPage, weak_factory_.GetWeakPtr(),
                     cursor));
}

void AgentTranscript::OnPage(int cursor, std::optional<base::DictValue> page) {
  const auto* events = page ? page->FindList("events") : nullptr;
  if (!events) {
    Finish(cursor == 0 ? Result::kUnreadable : Result::kPartly);
    return;
  }
  for (const auto& value : *events) {
    const auto* event = value.GetIfDict();
    const auto* data = event ? event->FindDict("data") : nullptr;
    const int sequence = event ? event->FindInt("seq").value_or(0) : 0;
    if (data && sequence > 0) {
      sequence_ = std::max(sequence_, sequence);
      Add(sequence, std::string(Text(*event, "kind")), *data);
    }
  }
  const int next = page->FindInt("continuation").value_or(0);
  if (next <= cursor) {
    Finish(Result::kComplete);
  } else if (!Read(next)) {
    Finish(Result::kPartly);
  }
}

void AgentTranscript::Add(int sequence,
                          const std::string& kind,
                          const base::DictValue& data) {
  if (kind == krypton_agent::kDrawingRecord) {
    AddDrawing(data);
  } else if (kind == krypton_agent::kEntryRecord) {
    entries_.push_back(krypton_agent::LoadEntry(data));
  } else if (kind == krypton_agent::kSourcesRecord) {
    if (!reply_id_.empty()) {
      card_->SetSources(reply_id_, krypton_agent::LoadSources(data));
    }
  } else if (kind == krypton_agent::kAnswerRecord) {
    StartReply(sequence, Text(data, "text"));
  } else if (kind == krypton_agent::kUserRecord ||
             kind == krypton_agent::kErrorRecord) {
    FlushWork(sequence);
    const auto id = MessageId(
        kind == krypton_agent::kUserRecord ? "user" : "error", sequence);
    card_->Append(id, Text(data, "text"));
    card_->Finish(id);
  }
}

void AgentTranscript::AddDrawing(const base::DictValue& data) {
  const auto name = Text(data, "name");
  if (data.FindBool("replaces").value_or(false)) {
    // Only the last version shows, in the place of the first one.
    for (auto& drawing : drawings_) {
      if (Text(drawing, "name") == name) {
        const int offset = drawing.FindInt("offset").value_or(0);
        drawing = data.Clone();
        drawing.Set("offset", offset);
        return;
      }
    }
    if (const auto shown = shown_drawings_.find(name);
        shown != shown_drawings_.end()) {
      shown->second =
          card_->ReplaceHtml(shown->second, std::string(Text(data, "html")),
                             std::string(Text(data, "title")), Height(data),
                             krypton_agent::LoadSources(data));
      return;
    }
  }
  drawings_.push_back(data.Clone());
}

void AgentTranscript::StartReply(int sequence, std::string_view text) {
  reply_id_ = MessageId("assistant", sequence);
  card_->Append(reply_id_, text);
  for (auto& entry : std::exchange(entries_, {})) {
    card_->SetItem(reply_id_, std::move(entry));
  }
  for (const auto& drawing : std::exchange(drawings_, {})) {
    const auto offset = drawing.FindInt("offset");
    shown_drawings_.insert_or_assign(
        std::string(Text(drawing, "name")),
        card_->ShowHtml(reply_id_, std::string(Text(drawing, "html")),
                        std::string(Text(drawing, "title")), Height(drawing),
                        krypton_agent::LoadSources(drawing),
                        offset
                            ? std::make_optional<uint32_t>(std::max(0, *offset))
                            : std::nullopt));
  }
  card_->Finish(reply_id_);
}

void AgentTranscript::FlushWork(int sequence) {
  if (!entries_.empty() || !drawings_.empty()) {
    StartReply(sequence, {});
  }
  reply_id_.clear();
}

void AgentTranscript::Finish(Result result) {
  if (!entries_.empty() || !drawings_.empty()) {
    FlushWork(++sequence_);
  }
  card_ = nullptr;
  std::move(done_).Run(result, sequence_);
}

}  // namespace krypton_ui
