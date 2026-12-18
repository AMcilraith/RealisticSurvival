#pragma once

#include <functional>
#include <string>

namespace pv {

// On Windows (and Wine), intercept ShellExecute from discord_partner_sdk.dll so we
// always print/save the Discord OAuth URL and can re-open via the default browser.
using AuthorizeUrlHandler = std::function<void(const std::string& url)>;

bool InstallShellOpenHook(AuthorizeUrlHandler on_url);
void UninstallShellOpenHook();

}  // namespace pv
