#pragma once

#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>

namespace rug::win {

bool openShellItem(HWND owner, PCIDLIST_ABSOLUTE item, bool waitForHandler = false);
HRESULT renameShellItem(IShellFolder& parent, HWND owner, PCUITEMID_CHILD item, LPCWSTR name,
    PITEMID_CHILD* result);

} // namespace rug::win
