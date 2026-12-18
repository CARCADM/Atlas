#pragma once

#include "PhysicsWorld.hpp"
#include "atlas_export.hpp"
#include "renderer.hpp"

#include <optional>

/** @brief Own a mesh, a simulated body, or both. Construction registers the components.
 *  Main thread only. Destroy visible objects before the last window. A world may be cleared
 *  or destroyed first, leaving the object at its last pose. Keep objects at stable addresses. */
class GameObject {
public:
    /** @brief Take ownership of a renderable and draw it at each presentation. */
    explicit ATLAS_API GameObject(Renderer mesh);
    /** @brief Create an invisible body, useful for a player controller. */
    ATLAS_API GameObject(PhysicsWorld& world, const PhysicsObject& body, float gravityFactor = 1);
    /** @brief Register both components. The body's transform supplies the initial and simulated mesh pose. */
    ATLAS_API GameObject(PhysicsWorld& world, Renderer mesh, const PhysicsObject& body, float gravityFactor = 1);
    ATLAS_API ~GameObject();
    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;

    /** @brief Check which components are currently attached. Hidden meshes remain attached. */
    bool hasRenderable() const noexcept { return mesh_.has_value(); }
    bool hasPhysics() const noexcept { return link_.world != nullptr; }
    /** @brief Borrow the owned mesh for direct edits. Do not move it out. Throws if absent. */
    ATLAS_API Renderer& renderable();
    /** @brief Borrow the mesh's editable surface. */
    Material& material() { return renderable().material; }
    /** @brief Toggle automatic drawing independently of simulation. */
    ATLAS_API void setVisible(bool visible);
    /** @brief Read the latest world pose, including updates from the physics buffer. */
    const Transform& transform() const noexcept { return mesh_ ? mesh_->transform : pose_; }
    /** @brief Move or resize both components. Rebuilds a linked body while preserving its velocities. */
    ATLAS_API void setTransform(const Transform& transform);

    /** @brief Borrow the simulation and its live ID for direct edits. Physics operations throw if detached. */
    ATLAS_API PhysicsWorld& physicsWorld() const;
    ATLAS_API PhysicsWorld::BodyId bodyId() const;
    /** @brief Return a detached snapshot for inspection or editing. */
    PhysicsObject physicsObject() const { return physicsWorld().body(bodyId()); }
    /** @brief Attach or replace physics using the supplied body's pose. */
    ATLAS_API void setPhysicsObject(PhysicsWorld& world, const PhysicsObject& body, float gravityFactor = 1);
    /** @brief Detach the body and retain the last pose. */
    ATLAS_API void removePhysics();
    /** @brief Set linear velocity in world units per second. */
    void setVelocity(Vector velocity) { physicsWorld().setVelocity(bodyId(), velocity); }
    /** @brief Set world spin in radians per second. */
    void setAngularVelocity(Vector spin) { physicsWorld().setAngularVelocity(bodyId(), spin); }
    /** @brief Change surface friction, including on static bodies. */
    void setFriction(float friction) { physicsWorld().setFriction(bodyId(), friction); }
    /** @brief Teleport to a position, restore initial orientation and clear spin. */
    void resetBody(Vector position, Vector velocity = {}) { physicsWorld().resetBody(bodyId(), position, velocity); }
    /** @brief Check the last solver substep for contact with another object in this world. */
    [[nodiscard]] ATLAS_API bool hadContact(const GameObject& other) const;

private:
    std::optional<Renderer> mesh_;
    Transform pose_;
    PhysicsWorld::Link link_;
};
