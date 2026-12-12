#pragma once

struct OutdoorState;

namespace INANOA {
    class MyCameraManager;
}

void renderOutdoorGui(OutdoorState& state, INANOA::MyCameraManager* cameras);
void configureOutdoorSmokeFrame(OutdoorState& state, int frame, INANOA::MyCameraManager* cameras);
bool checkOutdoorSmokeFrame(const OutdoorState& state, int frame);
