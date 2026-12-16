#pragma once

#include <stddef.h>
#include <stdint.h>

#include "detection_settings.h"
#include "radio_link.h"

// The server side of the simulation: splits a model package
// into fragments and queues them as downlinks, as a LoRaWAN
// application server would. `corruptFragment` damages one
// fragment on the way, and `skipFragment` loses one, to show
// what the device does with them.
namespace SimServer {

bool sendPackage(VirtualLoRaLink &link, uint16_t version,
                 const uint8_t *package, size_t length,
                 int corruptFragment = -1,
                 int skipFragment = -1);
bool sendSettings(VirtualLoRaLink &link,
                  const DetectionSettings &s);

}  // namespace SimServer
