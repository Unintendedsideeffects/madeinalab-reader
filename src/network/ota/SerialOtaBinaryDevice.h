#pragma once

#include "network/ota/SerialOtaBinary.h"

class HWCDC;
struct OtaFlashOps;

namespace serial_ota {

// Owns the serial stream until a verified image, explicit abort, or timeout.
bool receiveBinaryImage(HWCDC& serial, const Manifest& manifest, const OtaFlashOps& flash);

}  // namespace serial_ota
