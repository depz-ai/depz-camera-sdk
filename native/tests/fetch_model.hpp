// SPDX-License-Identifier: Apache-2.0
//
// models::resolve as a call does it: a download step told to `heard` (NULL: nobody).
#pragma once

#include <string>

#include "engines/errors.hpp"
#include "heard.hpp"
#include "models/model_file.hpp"

namespace depz::testing {

inline void fetch_model(const models::ModelFile &f, const std::string &target, Heard *heard = nullptr,
                        const std::string &index = "", const models::LogSink &log = {}) {
  progress::Teller tell(heard != nullptr ? progress::Listener{&Heard::fn, heard} : progress::Listener{});
  progress::Step step(tell);
  if (!tell.begin(DEPZ_PROGRESS_STEP_DOWNLOAD, f.filename)) throw engines::EngineError(DEPZ_E_ABORTED, "stopped at the begin");
  models::resolve(f, target, tell, index, log);
  step.end();
}

}  // namespace depz::testing
