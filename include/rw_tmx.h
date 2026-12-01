#ifndef RW_TMX_H
#define RW_TMX_H
#include "rw_terrain.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 来自地图的路径使用 UTF-8，相对于 tilesets 资源根。返回的数据在解析该 TSX 期间有效。 */
typedef int32_t (*rw_read_tileset)(void *context, const char *name, const void **data, size_t *size);

/* 需要 CMake 的 RW_WITH_TMX。读取静态地形，成功时返回新世界；单位与触发器另行加载。 */
RW_API int32_t rw_world_from_tmx(const void *xml, size_t size, rw_read_tileset reader,
                                 void *context, uint32_t capacity, rw_world **result);
#ifdef __cplusplus
}
#endif
#endif
