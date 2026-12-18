#pragma once

#include "PhysicsObject.hpp"
#include "atlas_export.hpp"

#include <cstdint>
#include <memory>

/** @brief Own a simulation of up to 1024 rigid bodies. Access one world from one thread.
 *  Gravity is -9.81 on Y. Positions and velocities use scene units and seconds. */
class PhysicsWorld {
public:
    using BodyId = std::uint64_t;

    ATLAS_API PhysicsWorld();
    ATLAS_API ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    /** @brief Copy a positive-volume body and return a world-local ID. Zero mass is static.
     *  Set gravityFactor to zero for a flying body. Invalid shapes or motion throw. */
    ATLAS_API BodyId addBody(const PhysicsObject& object, float gravityFactor = 1.0f);
    /** @brief Replace all body settings and pose, preserving the ID and any linked transform.
     *  Use for collider or mass changes. The previous body survives invalid input. */
    ATLAS_API void replaceBody(BodyId id, const PhysicsObject& object, float gravityFactor = 1.0f);
    /** @brief Rebuild a collider at a new pose and scale, preserving motion and gravity. */
    ATLAS_API void setTransform(BodyId id, const Transform& transform);
    /** @brief Clear this world's physics buffer and detach linked objects. */
    ATLAS_API void clear() noexcept;
    /** @brief Release a body. Returns false for an unknown ID. */
    ATLAS_API bool removeBody(BodyId id);
    /** @brief Return a snapshot. All operations except removeBody throw for unknown IDs. */
    [[nodiscard]] ATLAS_API PhysicsObject body(BodyId id) const;
    /** @brief Replace a dynamic body's world-space velocity and wake it if moving. */
    ATLAS_API void setVelocity(BodyId id, Vector velocity);
    /** @brief Set world angular velocity in radians per second. Locked components are discarded. */
    ATLAS_API void setAngularVelocity(BodyId id, Vector angularVelocity);
    /** @brief Set finite nonnegative friction for a static or dynamic body. */
    ATLAS_API void setFriction(BodyId id, float friction);
    /** @brief Restore the original orientation, clear spin and teleport with the specified linear velocity. */
    ATLAS_API void resetBody(BodyId id, Vector position, Vector velocity = {});
    /** @brief Advance by 0 to 1 second in substeps of at most 1/120 second. Throws on solver capacity errors. */
    ATLAS_API void step(float seconds);
    /** @brief Whether the solver recorded this pair in the last simulation substep. */
    [[nodiscard]] ATLAS_API bool hadContact(BodyId first, BodyId second) const;

private:
    friend class GameObject;
    // Owned by a stationary GameObject. Either owner's destruction disconnects the link.
    struct Link {
        PhysicsWorld* world = nullptr;
        BodyId id = 0;
        Transform* output = nullptr;
    };
    void linkBody(BodyId id, Link& link, Transform& output);
    BodyId createBody(const PhysicsObject& object, float gravityFactor);
    struct State;
    std::unique_ptr<State> state_;
};
