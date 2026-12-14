#pragma once

namespace jy::AutoStart {

bool isSupported();
bool isEnabled();
bool needsRepair();
bool setEnabled(bool enabled);

} // namespace jy::AutoStart
