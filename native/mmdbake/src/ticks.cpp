#include "ticks.h"
#include "fields.h"

#include <btBulletDynamicsCommon.h>

#include <algorithm>
#include <deque>
#include <unordered_map>
#include <vector>

namespace ticks
{
namespace
{
    struct Kin
    {
        btTransform prev, target;
        bool fresh = true;
        unsigned frame = 0;
    };

    btDiscreteDynamicsWorld* g_world = nullptr;
    bool g_interp = false;
    float g_follow = 0.0f;
    int g_iters = 0;
    std::unordered_map<btRigidBody*, Kin> g_kin;
    // Time line, seconds since Install: the pose given to BeginFrame is the pose at g_tFrame,
    // the previous one at g_tFrame - g_dt. g_tPhys is how far the physics has stepped.
    double g_tFrame = 0, g_tPhys = 0, g_dt = 0;
    unsigned g_frame = 0;

    // follow: dynamic body -> the bone-driven body its joint chain hangs from
    std::unordered_map<btRigidBody*, btRigidBody*> g_anchor;
    std::unordered_map<btRigidBody*, btTransform> g_last;   // anchor transform at the previous sub step

    void BuildAnchors()
    {
        g_anchor.clear();
        std::unordered_map<btRigidBody*, std::vector<btRigidBody*>> adj;
        for (int i = 0; i < g_world->getNumConstraints(); i++)
        {
            btTypedConstraint* c = g_world->getConstraint(i);
            btRigidBody* a = &c->getRigidBodyA();
            btRigidBody* b = &c->getRigidBodyB();
            adj[a].push_back(b);
            adj[b].push_back(a);
        }
        // breadth first from every bone-driven body: each dynamic body gets the nearest one
        std::deque<btRigidBody*> q;
        std::unordered_map<btRigidBody*, btRigidBody*> seen;
        for (auto& kv : adj)
            if (kv.first->isKinematicObject()) { seen[kv.first] = kv.first; q.push_back(kv.first); }
        while (!q.empty())
        {
            btRigidBody* n = q.front(); q.pop_front();
            for (btRigidBody* m : adj[n])
            {
                if (seen.count(m) || m->isStaticOrKinematicObject()) continue;
                seen[m] = seen[n];
                g_anchor[m] = seen[n];
                q.push_back(m);
            }
        }
    }

    btTransform Blend(const btTransform& a, const btTransform& b, btScalar t)
    {
        btTransform r;
        r.setOrigin(a.getOrigin().lerp(b.getOrigin(), t));
        r.setRotation(a.getRotation().slerp(b.getRotation(), t));
        return r;
    }

    void PreTick(btDynamicsWorld* world, btScalar timeStep)
    {
        if (g_interp && g_dt > 0)
        {
            // pose at the end of this sub step
            double a = 1.0 - (g_tFrame - (g_tPhys + timeStep)) / g_dt;
            btScalar alpha = (btScalar)std::clamp(a, 0.0, 1.0);
            for (auto& kv : g_kin)
            {
                btRigidBody* b = kv.first;
                const Kin& k = kv.second;
                if (k.fresh || k.frame != g_frame || !b->isKinematicObject()) continue;
                b->setWorldTransform(Blend(k.prev, k.target, alpha));
            }
        }
        if (g_follow > 0)
        {
            // carry each chain along with part of its anchor's motion in this sub step
            std::unordered_map<btRigidBody*, btTransform> delta;
            for (auto& kv : g_anchor)
            {
                btRigidBody* k = kv.second;
                if (delta.count(k)) continue;
                const btTransform& cur = k->getWorldTransform();
                auto it = g_last.find(k);
                delta[k] = it == g_last.end() ? btTransform::getIdentity() : cur * it->second.inverse();
            }
            for (auto& kv : g_anchor)
            {
                btRigidBody* b = kv.first;
                if (b->isStaticOrKinematicObject()) continue;
                const btTransform& t = b->getWorldTransform();
                b->setWorldTransform(Blend(t, delta[kv.second] * t, g_follow));
            }
            for (auto& kv : delta) g_last[kv.first] = kv.first->getWorldTransform();
        }
        g_tPhys += timeStep;
        fields::Apply(world, timeStep);
    }
}

void SetOptions(float follow, int iterations)
{
    g_follow = std::clamp(follow, 0.0f, 1.0f);
    g_iters = iterations;
}

void Install(btDiscreteDynamicsWorld* world, bool interpolate)
{
    g_world = world;
    g_interp = interpolate;
    g_kin.clear();
    g_anchor.clear();
    g_last.clear();
    g_tFrame = g_tPhys = g_dt = 0;
    if (g_iters > 0) world->getSolverInfo().m_numIterations = g_iters;
    world->setInternalTickCallback(PreTick, nullptr, true);
}

void BeginFrame(float dt)
{
    if (!g_world) return;
    g_dt = dt;
    g_tFrame += dt;
    g_frame++;
    if (g_tPhys < g_tFrame - 2.0 * dt) g_tPhys = g_tFrame - dt;   // physics was stepped without us: resync
    if (g_follow > 0) BuildAnchors();   // cheap; bodies can switch between dynamic and kinematic
    if (!g_interp) return;
    auto& objs = g_world->getCollisionObjectArray();
    for (int i = 0; i < objs.size(); i++)
    {
        btRigidBody* b = btRigidBody::upcast(objs[i]);
        if (!b || !b->isKinematicObject()) continue;
        btTransform t = b->getWorldTransform();
        if (b->getMotionState()) b->getMotionState()->getWorldTransform(t);
        auto it = g_kin.find(b);
        if (it == g_kin.end()) { Kin k; k.prev = k.target = t; k.fresh = true; k.frame = g_frame; g_kin.emplace(b, k); continue; }
        // was not kinematic last frame: no previous pose to come from
        it->second.prev = it->second.frame + 1 == g_frame ? it->second.target : t;
        it->second.frame = g_frame;
        it->second.target = t;
        it->second.fresh = false;
    }
}
}
