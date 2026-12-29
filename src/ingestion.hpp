#pragma once
#include "common.hpp"
#include <cstddef>

class Store;
std::size_t ingest_frame(Store& store,const json& frame);
