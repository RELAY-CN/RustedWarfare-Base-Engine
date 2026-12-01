#include "rw_tmx.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); return 1; } } while (0)
#define MAP_START "<map orientation='orthogonal' width='2' height='2' tilewidth='20' tileheight='20'>"
#define GROUND "<layer name='Ground' width='2' height='2'><data encoding='base64'>"

static int32_t read_set(void *context, const char *name, const void **data, size_t *size) {
    const char *xml = "<tileset><tile id='1'><properties><property name='water'/>"
                      "</properties></tile></tileset>";
    ++*(int *)context;
    if (strcmp(name,"land.tsx")) return RW_NOT_FOUND;
    *data = xml;
    *size = strlen(xml);
    return RW_OK;
}

int main(void) {
    /* GID 3 被第一个 TSX 的越界属性覆盖时，会错误地阻挡左上角。 */
    const char valid[] = MAP_START
        "<tileset firstgid='1'><tile id='2'><properties><property name='lava'/>"
        "</properties></tile></tileset><tileset firstgid='3' source='../../land.tsx'/>"
        GROUND "AwAAAAQAAAAAAAAAAAAAAA==</data></layer></map>";
    int calls = 0;
    rw_world *world = NULL;
    CHECK(rw_world_from_tmx(valid, sizeof(valid)-1, read_set, &calls, 2, &world) == RW_OK);
    CHECK(world != NULL && calls == 1);
    rw_tile_info info;
    CHECK(rw_world_tile_info(world,RW_MOVE_LAND,0,0,&info) == RW_OK && !info.blocked);
    CHECK(rw_world_tile_info(world,RW_MOVE_LAND,1,0,&info) == RW_OK && info.blocked);
    CHECK(rw_world_tile_info(world,RW_MOVE_WATER,1,0,&info) == RW_OK && !info.blocked);
    rw_world *old = world;
    CHECK(rw_world_from_tmx(valid,sizeof(valid)-1,NULL,NULL,2,&world) == RW_NOT_FOUND && world == old);
    const char *bad[] = {MAP_START "</map>", MAP_START GROUND "AA==</data></layer></map>",
        MAP_START GROUND "!!</data></layer></map>", MAP_START GROUND "AAAA=A</data></layer></map>",
        MAP_START "<layer name='Ground' width='2' height='2'><data encoding='base64' "
        "compression='gzip'>AAAA</data></layer></map>", "<!DOCTYPE map>" MAP_START "</map>"};
    for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i)
        CHECK(rw_world_from_tmx(bad[i],strlen(bad[i]),NULL,NULL,1,&world) == RW_INVALID && world == old);
    rw_world_destroy(world);
    puts("C TMX contract checks passed");
    return 0;
}
