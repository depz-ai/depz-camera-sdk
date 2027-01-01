// SPDX-License-Identifier: Apache-2.0
//
// depz_progress_print (depz/base/callbacks.h): the words, and what is written when. show() is a function of the
// events alone, so contracts/sdk/progress_vectors.json holds what it writes. ASCII only: a console of any kind
// and any code page. Internal.
#pragma once

#include <depz/depz.h>

#include <string>

struct depz_context;

namespace depz::progress {

// What is on the screen of the steps told on one thread.
struct Shown {
  bool said = false;     // something of this step was written
  size_t line = 0;       // the length of the line that is not ended yet
  double at_s = 0;       // of the step, when it was
  depz_progress_detail detail = DEPZ_PROGRESS_DETAIL_NONE;
  int32_t item = 0;
};

// The event in words for a person.
std::string words(const depz_progress_event_t &e);

// What is to be written for the event ("": nothing). mode: AUTO is one line of a terminal that is `width` wide.
std::string show(Shown &s, depz_progress_mode mode, int width, const depz_progress_event_t &e);

// Whether depz_progress_print would ever write for this context (NULL: DEPZ_PROGRESS_MODE_AUTO).
bool shows(const depz_context *ctx);

}  // namespace depz::progress
