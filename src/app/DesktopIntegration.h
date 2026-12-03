#pragma once

namespace DesktopIntegration {

// Make sure a user-local .desktop entry and icon exist so the app shows up in
// the desktop environment's launcher/menu without a separate install step.
// Does nothing on non-Linux platforms or when a packaged entry already exists.
void ensureInstalled();

}
