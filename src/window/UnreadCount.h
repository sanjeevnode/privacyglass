#pragma once

// Parses the leading "(n)" from a WhatsApp document title.
// Returns 0 when there is no badge to show. Exposed for --selfcheck.
int ParseUnreadCount(const wchar_t* title);
