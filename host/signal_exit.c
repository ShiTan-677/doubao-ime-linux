// SPDX-License-Identifier: GPL-2.0-or-later
/* Signal the original service's own exit event so it shuts down cleanly. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int main(void) {
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\DoubaoIme_ExitEvent");
    if (!event)
        return 1;
    BOOL ok = SetEvent(event);
    CloseHandle(event);
    return ok ? 0 : 2;
}
