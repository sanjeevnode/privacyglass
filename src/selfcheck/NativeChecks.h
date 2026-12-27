#pragma once

// The platform-independent half of --selfcheck. Returns 0 when everything
// passes, otherwise a distinct exit code naming the failed check (3 settings,
// 5 unread count, 6 shortcut, 7 links). 1 and 2 belong to the JS self-check and
// 4 to the Windows updater's version compare.
int RunNativeChecks();
