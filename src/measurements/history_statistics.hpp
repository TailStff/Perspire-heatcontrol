#pragma once
#include "common.hpp"

class Store;

// Read-only, on-demand counts of historical values across both stores.
class HistoryStatistics {
    Store& store_;
public:
    explicit HistoryStatistics(Store& store) : store_(store) {}
    json collect() const;
};
