#include <gtest/gtest.h>
#include <entt/entt.hpp>

struct PositionComponent {
    float x, y;
    PositionComponent(float x = 0, float y = 0) : x(x), y(y) {}
};

struct VelocityComponent {
    float dx, dy;
    VelocityComponent(float dx = 0, float dy = 0) : dx(dx), dy(dy) {}
};

TEST(HistoryTest, CreateSnapshotAndRollback) {
    entt::registry registry;
    entt::history<entt::entity> history{registry};

    // Create an entity
    const auto entity = registry.create();
    
    // Add a component
    registry.emplace<PositionComponent>(entity, 10.f, 20.f);
    
    // Create a snapshot
    const auto snapshot = history.create_snapshot("Initial state");
    
    // Modify the component
    registry.patch<PositionComponent>(entity, [](auto& pos) { pos.x = 30.f; pos.y = 40.f; });
    
    // Add another component
    registry.emplace<VelocityComponent>(entity, 5.f, 10.f);
    
    // Rollback to the snapshot
    history.rollback(snapshot);
    
    // Verify the entity still exists
    EXPECT_TRUE(registry.valid(entity));
    
    // Verify the PositionComponent is back to initial state
    EXPECT_TRUE(registry.all_of<PositionComponent>(entity));
    const auto& pos = registry.get<PositionComponent>(entity);
    EXPECT_EQ(pos.x, 10.f);
    EXPECT_EQ(pos.y, 20.f);
    
    // Verify the VelocityComponent was removed
    EXPECT_FALSE(registry.all_of<VelocityComponent>(entity));
}

TEST(HistoryTest, EntityCreationDestruction) {
    entt::registry registry;
    entt::history<entt::entity> history{registry};

    // Create a snapshot
    history.create_snapshot("No entities");
    
    // Create an entity
    const auto entity = registry.create();
    
    // Create another snapshot
    history.create_snapshot("With entity");
    
    // Destroy the entity
    registry.destroy(entity);
    
    // Rollback to "With entity" snapshot
    history.rollback_previous();
    
    // Verify entity exists
    EXPECT_TRUE(registry.valid(entity));
    
    // Rollback to "No entities" snapshot
    history.rollback_previous();
    
    // Verify entity does not exist
    EXPECT_FALSE(registry.valid(entity));
}

TEST(HistoryTest, ComponentRemovalRollback) {
    entt::registry registry;
    entt::history<entt::entity> history{registry};

    // Create entity with components
    const auto entity = registry.create();
    registry.emplace<PositionComponent>(entity, 10.f, 20.f);
    registry.emplace<VelocityComponent>(entity, 5.f, 10.f);
    
    // Create snapshot
    history.create_snapshot("With two components");
    
    // Remove PositionComponent
    registry.remove<PositionComponent>(entity);
    
    // Rollback
    history.rollback_previous();
    
    // Verify both components exist
    EXPECT_TRUE(registry.all_of<PositionComponent>(entity));
    EXPECT_TRUE(registry.all_of<VelocityComponent>(entity));
    
    // Verify PositionComponent values
    const auto& pos = registry.get<PositionComponent>(entity);
    EXPECT_EQ(pos.x, 10.f);
    EXPECT_EQ(pos.y, 20.f);
}

TEST(HistoryTest, MultipleRollbacks) {
    entt::registry registry;
    entt::history<entt::entity> history{registry};

    // Create entity
    const auto entity = registry.create();
    
    // Snapshot 1
    history.create_snapshot("Snapshot 1");
    registry.emplace<PositionComponent>(entity, 10.f, 20.f);
    
    // Snapshot 2
    history.create_snapshot("Snapshot 2");
    registry.patch<PositionComponent>(entity, [](auto& pos) { pos.x = 30.f; });
    
    // Snapshot 3
    history.create_snapshot("Snapshot 3");
    registry.emplace<VelocityComponent>(entity, 5.f, 10.f);
    
    // Rollback to Snapshot 2
    history.rollback(history.snapshots()[1]);
    
    // Verify state: Position (30, 20), no Velocity
    EXPECT_TRUE(registry.all_of<PositionComponent>(entity));
    EXPECT_FALSE(registry.all_of<VelocityComponent>(entity));
    const auto& pos1 = registry.get<PositionComponent>(entity);
    EXPECT_EQ(pos1.x, 30.f);
    EXPECT_EQ(pos1.y, 20.f);
    
    // Rollback to Snapshot 1
    history.rollback(history.snapshots()[0]);
    
    // Verify state: No components
    EXPECT_FALSE(registry.all_of<PositionComponent>(entity));
    EXPECT_FALSE(registry.all_of<VelocityComponent>(entity));
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}