#pragma once

#include <stddef.h>
#include <stdint.h>

// Deliberately broken deployments of the greenhouse model. Each
// one is started and checked exactly as the real deployment is,
// and the catalogue reports which check catches it.
void runFaultCatalogue(uint8_t *arena, size_t arenaBytes,
                       size_t minimumGreenhouseArena);
