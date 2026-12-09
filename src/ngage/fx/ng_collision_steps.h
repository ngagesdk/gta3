#pragma once

// Player-controlled entities and objects retain their original substep count.
inline int NgCollisionSteps(int requested, bool nonPlayerPedOrVehicle, int limit)
{
    return nonPlayerPedOrVehicle && requested > limit ? limit : requested;
}
