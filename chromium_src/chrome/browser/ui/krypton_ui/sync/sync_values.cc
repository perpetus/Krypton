// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_values.h"

#include <utility>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/strings/string_view_util.h"
#include "crypto/process_bound_string.h"

namespace krypton_ui {
namespace {

template <typename T>
base::span<const T> View(const T* data, size_t size) {
  // SAFETY: The module passes arrays with their size, and `data` may only be
  // null if that is 0.
  return UNSAFE_BUFFERS(base::span(data, size));
}

std::string_view Text(const KsBytes& bytes) {
  return base::as_string_view(View(bytes.data, bytes.size));
}

}  // namespace

KsBytes BorrowSyncBytes(std::string_view text) {
  return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

std::string CopySyncBytes(const KsBytes& bytes) {
  return std::string(Text(bytes));
}

SyncOffer CopySyncOffer(const KsApply& apply) {
  SyncOffer offer{apply.number, apply.expects, apply.revision, {}};
  for (const KsList& list : View(apply.lists, apply.list_count)) {
    SyncList& copy = offer.lists[static_cast<KsKind>(list.kind)];
    copy.items.reserve(list.item_count);
    for (const KsItem& item : View(list.items, list.item_count)) {
      SyncItem& row = copy.items.emplace_back();
      row.id = item.id;
      for (const KsField& field : View(item.fields, item.field_count)) {
        row.fields.emplace(field.number, CopySyncBytes(field.value));
      }
    }
  }
  return offer;
}

SyncReport CopySyncReport(const KsReport& report) {
  SyncReport copy;
  copy.phase = report.phase;
  copy.problem = report.problem;
  copy.code = CopySyncBytes(report.code);
  copy.is_current = report.is_current;
  copy.needs_key = report.needs_key;
  copy.recovery_key.assign(Text(report.recovery_key));
  copy.devices.reserve(report.device_count);
  for (const KsDevice& device : View(report.devices, report.device_count)) {
    copy.devices.push_back(
        {CopySyncBytes(device.id), CopySyncBytes(device.name), device.is_me});
  }
  return copy;
}

std::vector<SyncRecord> CopySyncRecords(const KsRecord* records, size_t count) {
  std::vector<SyncRecord> copy;
  copy.reserve(count);
  for (const KsRecord& record : View(records, count)) {
    copy.push_back({CopySyncBytes(record.key),
                    crypto::SecureString(Text(record.value)),
                    record.is_secret});
  }
  return copy;
}

std::vector<std::string> CopySyncKeys(const KsBytes* keys, size_t count) {
  std::vector<std::string> copy;
  copy.reserve(count);
  for (const KsBytes& key : View(keys, count)) {
    copy.push_back(CopySyncBytes(key));
  }
  return copy;
}

BorrowedSyncBrowser::BorrowedSyncBrowser(const SyncBrowser& browser) {
  for (const auto& [kind, list] : browser.lists) {
    std::vector<KsItem> items;
    items.reserve(list.items.size());
    for (const SyncItem& item : list.items) {
      std::vector<KsField> fields;
      fields.reserve(item.fields.size());
      for (const auto& [number, value] : item.fields) {
        fields.push_back({number, BorrowSyncBytes(value)});
      }
      items.push_back({item.id, fields.data(), fields.size()});
      // Moving a vector keeps its elements where they are.
      fields_.push_back(std::move(fields));
    }
    lists_.push_back({static_cast<uint32_t>(kind), list.next_id, items.data(),
                      items.size()});
    items_.push_back(std::move(items));
  }
  browser_ = {browser.revision, browser.applied, lists_.data(), lists_.size()};
}

BorrowedSyncBrowser::~BorrowedSyncBrowser() = default;

}  // namespace krypton_ui
