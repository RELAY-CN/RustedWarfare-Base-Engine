#ifndef RW_INTERNAL_H
#define RW_INTERNAL_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>

/* 明确支持域避免无穷循环/中间值溢出；拒绝时公共操作不产生部分修改。 */
static inline int rw_finite_game_value(float value) {
    return isfinite(value) && value >= -1000000.0f && value <= 1000000.0f;
}

/* 指针必须指向有效对象；差值比较避免地址加法溢出及无关指针的关系比较。 */
static inline int rw_ranges_overlap(const void *a, size_t asize, const void *b, size_t bsize) {
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x <= y ? y - x < asize : x - y < bsize;
}
#endif
