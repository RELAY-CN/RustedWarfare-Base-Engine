#ifndef RW_TMX_H
#define RW_TMX_H
#include "rw_terrain.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 读取 TMX 引用的外部 TSX，回调在当前解析调用中同步执行。
 * @param context 原样传回 rw_world_from_tmx 的宿主上下文。
 * @param name UTF-8 路径，相对于 tilesets 资源根；宿主负责资源访问策略。
 * @param data 写入借用的 TSX 数据地址，至少存活到当前 TSX 解析结束，不由引擎释放。
 * @param size 写入 TSX 字节数。
 * @return RW_OK 表示读取成功；RW_NOT_FOUND 尝试其他候选路径，其他状态直接使解析失败。
 */
typedef int32_t (*rw_read_tileset)(void *context, const char *name, const void **data, size_t *size);

/** 从内存 TMX 构建静态地形世界，需要 CMake 的 RW_WITH_TMX。
 * @param xml 本次调用期间有效的 TMX 字节，无需以 NUL 结尾。
 * @param size TMX 字节数。
 * @param reader 外部 TSX 读取回调；地图不引用外部 TSX 时可为空。
 * @param context 传给 reader 的宿主上下文。
 * @param capacity 世界的最大活列表单位数，须满足 rw_world_create 的限制。
 * @param result 非空可写输出；仅成功时写入，调用方负责 rw_world_destroy。
 * @return RW_OK 或负错误码；失败清理本次世界和解析资源，单位与触发器需另行加载。
 */
RW_API int32_t rw_world_from_tmx(const void *xml, size_t size, rw_read_tileset reader,
                                 void *context, uint32_t capacity, rw_world **result);
#ifdef __cplusplus
}
#endif
#endif
