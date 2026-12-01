#pragma once
// Work done inside Bullet before every physics sub step (one internal tick callback per world):
//
// - Kinematic interpolation: bodies that follow bones (and scene colliders) normally jump to the new
//   frame's pose at the first sub step of a frame. With fast motion a leg can move 0.5 m in one frame
//   and pass straight through thin skirt / hair bodies. Here they move along with the sub steps
//   instead (position lerp, rotation slerp from the previous frame's pose to the new one).
// - Force fields (fields.h).

class btDiscreteDynamicsWorld;

namespace ticks
{
    // follow: 0..1, how much of the motion of the bone-driven body a joint chain hangs from is carried
    //         over to the chain directly each sub step (0 = plain MMD physics). Fast turns and jumps
    //         then no longer have to drag the chain along through the joints alone.
    // iterations: constraint solver iterations (0 = Bullet's default, 10)
    void SetOptions(float follow, int iterations);
    void Install(btDiscreteDynamicsWorld* world, bool interpolate);
    // Call after the new pose is set and before the physics update that advances by dt seconds.
    void BeginFrame(float dt);
}
