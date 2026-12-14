// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/tab_archive_store.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <ranges>
#include <string_view>
#include <utility>

#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/function_ref.h"
#include "base/pickle.h"
#include "base/strings/string_view_util.h"

namespace krypton_ui {
namespace {
constexpr int kVersion = 1;
constexpr size_t kMaxRecords = 200;
constexpr size_t kMaxBytes = 32 * 1024 * 1024;
// One length prefix and up to three padding bytes per record, plus header.
constexpr size_t kPayloadBudget = kMaxBytes - 16 - kMaxRecords * 8;
constexpr int kMaxNavigations = 1024;

std::optional<ArchivedTab> Decode(base::span<const uint8_t> bytes) {
  auto it = base::PickleIterator::WithData(bytes);
  ArchivedTab tab;
  int64_t archived, last_active;
  int count;
  if (!it.ReadString(&tab.id) || tab.id.empty() || !it.ReadUInt64(&tab.space) ||
      !it.ReadInt64(&archived) || !it.ReadInt64(&last_active) ||
      !it.ReadString(&tab.catalog) || !it.ReadInt(&tab.selected_navigation) ||
      !it.ReadInt(&count) || count <= 0 || count > kMaxNavigations ||
      tab.selected_navigation < 0 || tab.selected_navigation >= count) {
    return std::nullopt;
  }
  tab.archived = base::Time::FromInternalValue(archived);
  tab.last_active = base::Time::FromInternalValue(last_active);
  for (int index = 0; index < count; ++index) {
    const auto navigation = it.ReadData();
    if (!navigation) {
      return std::nullopt;
    }
    auto nav = base::PickleIterator::WithData(*navigation);
    if (!tab.navigations.emplace_back().ReadFromPickle(&nav)) {
      return std::nullopt;
    }
  }
  return tab;
}

std::string Encode(const ArchivedTab& tab) {
  if (tab.navigations.empty() || tab.navigations.size() > kMaxNavigations ||
      tab.selected_navigation < 0 ||
      static_cast<size_t>(tab.selected_navigation) >= tab.navigations.size()) {
    return {};
  }
  base::Pickle record;
  record.WriteString(tab.id);
  record.WriteUInt64(tab.space);
  record.WriteInt64(tab.archived.ToInternalValue());
  record.WriteInt64(tab.last_active.ToInternalValue());
  record.WriteString(tab.catalog);
  record.WriteInt(tab.selected_navigation);
  record.WriteInt(static_cast<int>(tab.navigations.size()));
  for (const auto& nav : tab.navigations) {
    base::Pickle navigation;
    // The full serialized bytes must fit the record. Passing a smaller budget
    // here would silently discard large entries inside the navigation pickle.
    nav.WriteToPickle(std::numeric_limits<int>::max(), &navigation);
    if (record.size() + navigation.size() + 8 > kPayloadBudget) {
      return {};
    }
    record.WriteData(navigation.AsBytes());
  }
  return std::string(base::as_string_view(record.AsBytes()));
}
}  // namespace

TabArchiveStore::TabArchiveStore(base::FilePath profile_directory)
    : path_(profile_directory.AppendASCII("Tab Archive")), readable_(Load()) {}
TabArchiveStore::~TabArchiveStore() = default;

bool TabArchiveStore::Load() {
  base::File file(path_, base::File::FLAG_OPEN | base::File::FLAG_READ |
                             base::File::FLAG_WIN_SHARE_DELETE);
  if (!file.IsValid()) {
    return file.error_details() == base::File::FILE_ERROR_NOT_FOUND;
  }
  std::string bytes;
  base::ScopedFILE stream(base::FileToFILE(std::move(file), "rb"));
  if (!stream ||
      !base::ReadStreamToStringWithMaxSize(stream.get(), kMaxBytes, &bytes)) {
    return false;
  }
  auto it = base::PickleIterator::WithData(base::as_byte_span(bytes));
  int version;
  size_t count;
  if (!it.ReadInt(&version) || version != kVersion || !it.ReadLength(&count) ||
      count > kMaxRecords) {
    return false;
  }
  std::vector<Record> loaded;
  loaded.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const auto entry = it.ReadData();
    if (!entry) {
      return false;
    }
    auto tab = Decode(*entry);
    if (!tab) {
      return false;
    }
    loaded.push_back(
        {std::move(*tab), std::string(base::as_string_view(*entry))});
  }
  records_ = std::move(loaded);
  return true;
}

bool TabArchiveStore::Write() {
  base::Pickle data;
  data.WriteInt(kVersion);
  data.WriteInt(static_cast<int>(records_.size()));
  for (const auto& record : records_) {
    data.WriteData(base::as_byte_span(record.bytes));
  }
  return data.size() <= kMaxBytes &&
         base::ImportantFileWriter::WriteFileAtomically(
             path_, base::as_string_view(data.AsBytes()));
}

std::vector<ArchivedTabSummary> TabArchiveStore::Index() const {
  std::vector<ArchivedTabSummary> index;
  index.reserve(records_.size());
  const auto cutoff = base::Time::Now() - kTabArchiveRetention;
  for (const auto& record : records_) {
    const auto& tab = record.tab;
    if (tab.archived > cutoff) {
      const auto& navigation = tab.navigations[tab.selected_navigation];
      index.push_back(
          {tab.id, navigation.virtual_url(), navigation.title(), tab.archived});
    }
  }
  return index;
}

bool TabArchiveStore::Add(ArchivedTab tab) {
  if (!readable_) {
    return false;
  }
  std::string bytes = Encode(tab);
  if (bytes.empty()) {
    return false;
  }
  std::ranges::stable_sort(
      records_, {}, [](const Record& entry) { return entry.tab.archived; });
  size_t used = bytes.size();
  for (const auto& record : records_) {
    used += record.bytes.size();
  }
  const auto cutoff = tab.archived - kTabArchiveRetention;
  size_t drop = 0;
  while (drop < records_.size() &&
         (used > kPayloadBudget || records_.size() - drop >= kMaxRecords ||
          records_[drop].tab.archived < cutoff)) {
    used -= records_[drop++].bytes.size();
  }
  evicted_.assign(std::make_move_iterator(records_.begin()),
                  std::make_move_iterator(records_.begin() + drop));
  records_.erase(records_.begin(), records_.begin() + drop);
  records_.push_back({std::move(tab), std::move(bytes)});
  if (Write()) {
    return true;
  }
  records_.pop_back();
  records_.insert(records_.begin(), std::make_move_iterator(evicted_.begin()),
                  std::make_move_iterator(evicted_.end()));
  evicted_.clear();
  return false;
}

bool TabArchiveStore::Finalize(const std::string& id, bool closed) {
  if (closed) {
    evicted_.clear();
    return true;
  }
  auto pending = std::ranges::find_if(
      records_, [&id](const Record& record) { return record.tab.id == id; });
  std::optional<Record> removed;
  if (pending != records_.end()) {
    removed.emplace(std::move(*pending));
    records_.erase(pending);
  }
  records_.insert(records_.begin(), std::make_move_iterator(evicted_.begin()),
                  std::make_move_iterator(evicted_.end()));
  const size_t count = evicted_.size();
  evicted_.clear();
  if (Write()) {
    return true;
  }
  records_.erase(records_.begin(), records_.begin() + count);
  if (removed) {
    records_.push_back(std::move(*removed));
  }
  return false;
}

bool TabArchiveStore::Erase(const std::string& id) {
  return EraseMatching([&id](const ArchivedTab& tab) { return tab.id == id; });
}

bool TabArchiveStore::Expire(base::Time now) {
  return EraseMatching([now](const ArchivedTab& tab) {
    return tab.archived <= now - kTabArchiveRetention;
  });
}

bool TabArchiveStore::Clear(base::Time begin, base::Time end) {
  if (!readable_ && begin.is_null() && end.is_max()) {
    readable_ = Write();
    return readable_;
  }
  return EraseMatching([begin, end](const ArchivedTab& tab) {
    return (begin.is_null() || tab.archived >= begin) &&
           (end.is_null() || tab.archived < end);
  });
}

bool TabArchiveStore::EraseMatching(
    base::FunctionRef<bool(const ArchivedTab&)> predicate) {
  if (!readable_) {
    return false;
  }
  std::vector<std::pair<size_t, Record>> removed;
  for (size_t i = records_.size(); i > 0; --i) {
    if (predicate(records_[i - 1].tab)) {
      removed.emplace_back(i - 1, std::move(records_[i - 1]));
      records_.erase(records_.begin() + i - 1);
    }
  }
  if (removed.empty() || Write()) {
    std::erase_if(evicted_, [&predicate](const Record& record) {
      return predicate(record.tab);
    });
    return true;
  }
  for (auto& [position, record] : std::ranges::reverse_view(removed)) {
    records_.insert(records_.begin() + position, std::move(record));
  }
  return false;
}

std::optional<ArchivedTab> TabArchiveStore::Read(const std::string& id) const {
  const auto it = std::ranges::find_if(
      records_, [&id](const Record& record) { return record.tab.id == id; });
  if (it == records_.end() ||
      it->tab.archived <= base::Time::Now() - kTabArchiveRetention) {
    return std::nullopt;
  }
  return it->tab;
}

std::optional<std::vector<std::string>> TabArchiveStore::ReferencedPartitions()
    const {
  if (!readable_) {
    return std::nullopt;
  }
  std::vector<std::string> ids;
  const auto cutoff = base::Time::Now() - kTabArchiveRetention;
  for (const auto& record : records_) {
    if (record.tab.archived <= cutoff) {
      continue;
    }
    for (const auto& navigation : record.tab.navigations) {
      const auto& key = navigation.storage_partition_key();
      if (key && key->first == "containers" && !key->second.empty()) {
        ids.push_back(key->second);
      }
    }
  }
  return ids;
}

}  // namespace krypton_ui
