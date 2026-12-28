// SPDX-License-Identifier: GPL-3.0-or-later
// Resolving a redirect's Location against the URL it came from (RFC 3986, section 5.2).
#pragma once

#include <string>
#include <string_view>

namespace tvcnet {

// Redirects followed in a row before a GET fails
inline constexpr int kMaxRedirects = 5;

// The absolute URL of `ref` seen from the absolute URL `base`, without its fragment; empty if the result is not
// http:// or https://.
std::string resolve_url(std::string_view base, std::string_view ref);

// 301, 302, 303, 307 and 308
bool is_redirect(int status);

}  // namespace tvcnet
