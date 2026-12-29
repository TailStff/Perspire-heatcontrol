#pragma once
#include "common.hpp"

class Store;
json usb_devices();
json usb_eject(const json& request);
json usb_export(Store& store,const json& request);
