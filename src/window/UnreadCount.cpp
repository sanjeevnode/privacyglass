#include "window/UnreadCount.h"

int ParseUnreadCount(const wchar_t* title) {
    if (!title) return 0;

    // WhatsApp formats the title as "(3) WhatsApp". Anything else means no
    // unread messages -- including the plain "WhatsApp" and the loading states.
    const wchar_t* p = title;
    while (*p == L' ') ++p;
    if (*p != L'(') return 0;

    ++p;
    int n = 0;
    bool digits = false;
    while (*p >= L'0' && *p <= L'9') {
        // Clamp rather than overflow on an absurd title.
        if (n < 100000) n = n * 10 + (*p - L'0');
        digits = true;
        ++p;
    }
    // WhatsApp uses "(99+)" past a threshold; accept the plus.
    if (*p == L'+') ++p;
    if (!digits || *p != L')') return 0;
    return n;
}
