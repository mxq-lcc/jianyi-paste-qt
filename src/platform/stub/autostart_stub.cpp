#include "platform/autostart.h"

namespace jy::AutoStart {

bool isSupported()
{
    return false;
}

bool isEnabled()
{
    return false;
}

bool needsRepair() { return false; }

bool setEnabled(bool)
{
    return false;
}

} // namespace jy::AutoStart
