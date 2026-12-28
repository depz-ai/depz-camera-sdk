// SPDX-License-Identifier: Apache-2.0
//
// iPhone and iPad: the HTTP stack (http.hpp) over the system's URLSession; no libcurl there. The system's
// certificate store, proxy settings and VPN apply. An app's App Transport Security refuses http:// unless its
// Info.plist allows it. Internal.
#pragma once

#include "net/http.hpp"

namespace depz::net::ios {

void fetch(const FetchRequest &req);
Response request(const Request &req);

}  // namespace depz::net::ios
