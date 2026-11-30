#pragma once

namespace gore {
    // From now on a fault prints the call stack it happened in before the process ends.
    void reportCrashes();
}
