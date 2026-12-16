#pragma once

namespace keyheld {

inline bool down(bool held, bool focused, bool& stale) {
    if (!held) stale = false;
    else if (!focused) stale = true;
    return focused && held && !stale;
}

}
