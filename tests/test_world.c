#include "rw_world.h"
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "failed line %d: %s\n", __LINE__, #condition); exit(1); \
} } while (0)

static rw_unit_state unit(uint32_t id, float x) {
    return (rw_unit_state){.motion={.x=x, .y_scale=1, .speed=1, .moved=1},
        .radius=10, .mass=3000, .id=id,
        .flags=RW_UNIT_MOBILE | RW_UNIT_ORDERABLE | RW_UNIT_CAN_MOVE | RW_UNIT_COLLIDABLE | RW_UNIT_ACTIVE};
}

int main(void) {
    rw_world_config cfg = {.capacity=2, .map_width=128, .map_height=128, .tile_width=20,
                           .tile_height=20, .tick=INT32_MAX};
    rw_world *world = NULL;
    CHECK(rw_world_create(NULL, &world) == RW_INVALID && world == NULL);
    CHECK(rw_world_create(&cfg, &world) == RW_OK);
    CHECK(rw_unit_state_size() == sizeof(rw_unit_state));
    CHECK(rw_collision_state_size() == sizeof(rw_collision_state));
    rw_unit_state a=unit(1,0), b=unit(2,12), read_a, read_b;
    rw_collision_state collision_a, collision_b;
    CHECK(rw_world_add(world,&a) == RW_OK && rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_add(world,&a) == RW_INVALID);
    rw_unit_state extra=unit(3,24);
    CHECK(rw_world_add(world,&extra) == RW_CAPACITY);
    CHECK(rw_world_collide(world,1,0,17) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK);
    CHECK(rw_world_get(world,2,&read_b,&collision_b) == RW_OK);
    CHECK(rw_float_bits(read_a.motion.push_x) == 0xc013fb9eu);
    CHECK(rw_float_bits(read_b.motion.push_x) == 0x4013fb9eu);
    CHECK(collision_a.neighbors.count == 1 && collision_a.neighbors.ids[0] == 2);
    CHECK(collision_b.neighbors.count == 0 && read_b.last_contact == 1);
    CHECK(read_a.next_query_ms == 250 && read_b.next_query_ms == 251);
    CHECK(read_a.collision_dirty == 1 && read_b.collision_dirty == 0);
    CHECK(rw_world_remove(world,2) == RW_OK);
    CHECK(rw_world_get(world,2,&read_b,&collision_b) == RW_NOT_FOUND);
    CHECK(rw_world_count(world) == 1);
    CHECK(rw_world_add(world,&extra) == RW_OK); /* 旧对象仍被候选引用，必须扩存而不能覆盖。 */
    CHECK(rw_world_collide(world,1,1,18) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK);
    CHECK(read_a.last_contact == 2 && read_a.last_contact_tick == 18);
    CHECK(collision_a.neighbors.ids[0] == 2);
    CHECK(rw_world_remove(world,1) == RW_OK && rw_world_remove(world,3) == RW_OK);
    for (uint32_t id=100;id<1100;++id) {
        a=unit(id,0);
        CHECK(rw_world_add(world,&a) == RW_OK);
        CHECK(rw_world_remove(world,id) == RW_OK);
    }
    a=unit(2000,0); b=unit(2001,1000000);
    a.motion.throttle=1; b.motion.throttle=1;
    CHECK(rw_world_add(world,&a) == RW_OK && rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_get(world,a.id,&read_a,&collision_a) == RW_OK);
    rw_unit_state before=read_a;
    rw_collision_state collision_before=collision_a;
    CHECK(rw_world_step(world,1) == RW_INVALID); /* 后面的单位失败，也不能提交前面的移动。 */
    CHECK(rw_world_get(world,a.id,&read_a,&collision_a) == RW_OK);
    CHECK(memcmp(&before,&read_a,sizeof(before)) == 0);
    CHECK(memcmp(&collision_before,&collision_a,sizeof(collision_a)) == 0);
    int32_t time=0,tick=0;
    CHECK(rw_world_clock(world,&time,&tick) == RW_OK && time == 1 && tick == 18);
    CHECK(rw_world_step(world,NAN) == RW_INVALID);
    CHECK(fesetround(FE_DOWNWARD) == 0);
    CHECK(rw_world_step(world,1) == RW_FLOAT_ENV);
    CHECK(fesetround(FE_TONEAREST) == 0);
    a.flags ^= RW_UNIT_MOBILE;
    CHECK(rw_world_set(world,&a) == RW_INVALID);
    CHECK(rw_world_remove(world,b.id) == RW_OK);
    CHECK(rw_world_collide(world,0,INT32_MAX-10,INT32_MAX) == RW_OK);
    CHECK(rw_world_step(world,1) == RW_OK);
    CHECK(rw_world_clock(world,&time,&tick) == RW_OK && time == INT32_MAX && tick == INT32_MIN);
    rw_world_destroy(world);
    cfg.capacity=1;
    CHECK(rw_world_create(&cfg,&world) == RW_OK);
    a=unit(1,1000000); a.motion.throttle=1; a.flags|=RW_UNIT_ATTACHED;
    CHECK(rw_world_add(world,&a) == RW_OK);
    CHECK(rw_world_step(world,1) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK && read_a.motion.x == 1000000);
    CHECK(rw_world_remove(world,1) == RW_OK);
    b=unit(2,0); b.last_contact=1;
    CHECK(rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_remove(world,2) == RW_OK);
    CHECK(rw_world_add(world,&a) == RW_INVALID); /* 新增单位的引用也必须参与上次回收。 */
    rw_world_destroy(world);
    rw_world_destroy(NULL);
    puts("C world contract checks passed");
    return 0;
}
