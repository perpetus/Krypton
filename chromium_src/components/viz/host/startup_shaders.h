// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef COMPONENTS_VIZ_HOST_STARTUP_SHADERS_H_
#define COMPONENTS_VIZ_HOST_STARTUP_SHADERS_H_

#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "components/viz/host/viz_host_export.h"

namespace viz {

// Hands the GPU process the compiled shaders that drew the last launch's first
// frames, before it draws this one's.
//
// The shader disk cache holds them too, but it reads its entries one by one
// through the browser's main thread, which is busy opening the first window.
// They then arrive after the GPU process has compiled the same shaders again.
// This keeps a copy of those few in one file, read on another thread while the
// GPU process starts. It only adds to the disk cache and never replaces it.
//
// Everything runs on the browser's main thread, except reading and writing.
class VIZ_HOST_EXPORT StartupShaders {
 public:
  using Shader = std::pair<std::string, std::string>;  // Key and binary.
  using DeliverCallback =
      base::RepeatingCallback<void(const std::string&, const std::string&)>;

  static StartupShaders& Get();

  StartupShaders(const StartupShaders&) = delete;
  StartupShaders& operator=(const StartupShaders&) = delete;

  // Starts reading `file`. Does nothing after the first call: only the GPU
  // process the browser starts with draws the first frames.
  void Load(const base::FilePath& file);

  // Runs `deliver` for each saved shader whose key starts with `prefix`, which
  // names the browser version and graphics driver. The others are dropped.
  void Deliver(std::string prefix, DeliverCallback deliver);

  // Notes a shader the GPU process has compiled. The ones compiled while the
  // browser starts are saved for the next launch.
  void Record(const std::string& key, const std::string& binary);

  // Forgets the shaders, here and on disk: one may have crashed the process.
  void Discard();

 private:
  friend class base::NoDestructor<StartupShaders>;
  struct ReadResult;

  StartupShaders();
  ~StartupShaders();

  void OnRead();
  void Save();

  base::FilePath file_;
  scoped_refptr<ReadResult> read_;
  base::TimeTicks loaded_at_;
  std::string prefix_;
  DeliverCallback deliver_;
  // What this launch was given, saved again beside what it recorded.
  std::vector<Shader> delivered_;
  base::flat_map<std::string, std::string> recorded_;

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace viz

#endif  // COMPONENTS_VIZ_HOST_STARTUP_SHADERS_H_
