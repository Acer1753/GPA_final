#pragma once

class MyTerrain;
class ViewFrustumSceneObject;

namespace INANOA {
    class MyCameraManager;
}
struct OutdoorState;

bool initOutdoorTargets(OutdoorState& state);
void destroyOutdoorTargets(OutdoorState& state);
void renderOutdoorScene(OutdoorState& state, MyTerrain* terrain, ViewFrustumSceneObject* frustum,
                        INANOA::MyCameraManager* cameras);
