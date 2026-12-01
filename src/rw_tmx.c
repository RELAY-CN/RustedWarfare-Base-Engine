#include "rw_tmx.h"
#include <expat.h>
#include <zlib.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct tile_def {
    uint32_t gid;
    rw_tile_properties props;
} tile_def;

typedef struct map_data {
    rw_world_config config;
    rw_map_tile *tiles;
    tile_def *defs;
    size_t defs_count, defs_capacity, set_begin;
    rw_read_tileset read;
    void *context;
    uint32_t first_gid, last_first_gid;
    int ground, sorted;
} map_data;

typedef struct xml_state {
    XML_Parser parser;
    map_data *map;
    int32_t error;
    int depth, tsx, tileset_depth, tile_depth, layer_depth, data_depth;
    int layer_index, compression, layer_has_data, root_seen;
    uint8_t *compressed;
    size_t length, capacity;
    uint32_t accumulator;
    unsigned bits, padding;
} xml_state;

static const char *attr(const char **attrs, const char *key) {
    for (; *attrs; attrs += 2) if (!strcmp(attrs[0], key)) return attrs[1];
    return NULL;
}

static int eq(const char *a, const char *b) { return a && strcmp(a, b) == 0; }

static int name_eq(const char *a, const char *lower) {
    if (!a) return 0;
    while (*a && *lower) {
        int c = (unsigned char)*a++;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != *lower++) return 0;
    }
    return *a == *lower;
}

static int number(const char *s, uint32_t max, uint32_t *value) {
    if (!s || !*s) return 0;
    uint32_t n = 0;
    for (; *s; ++s) {
        unsigned d = (unsigned char)*s - (unsigned)'0';
        if (d > 9 || n > (max - d) / 10u) return 0;
        n = 10u * n + d;
    }
    *value = n;
    return 1;
}

static void fail(xml_state *s, int32_t error) {
    s->error = error;
    XML_StopParser(s->parser, XML_FALSE);
}

static size_t cell_count(const map_data *m) {
    return (size_t)m->config.map_width * (size_t)m->config.map_height;
}

static void map_header(xml_state *s, const char **attrs) {
    uint32_t w, h, tw, th;
    if (!eq(attr(attrs,"orientation"),"orthogonal") ||
        !number(attr(attrs,"width"),32766,&w) || !number(attr(attrs,"height"),32766,&h) ||
        !number(attr(attrs,"tilewidth"),1000000,&tw) || !number(attr(attrs,"tileheight"),1000000,&th) ||
        !w || !h || !tw || !th || (uint64_t)w * tw > 1000000 || (uint64_t)h * th > 1000000 ||
        (uint64_t)w * h > SIZE_MAX / sizeof(rw_map_tile) || (uint64_t)w*h > UINT_MAX / 4u) {
        fail(s,RW_INVALID); return;
    }
    rw_world_config *c = &s->map->config;
    c->map_width = (int32_t)w; c->map_height = (int32_t)h;
    c->tile_width = (int32_t)tw; c->tile_height = (int32_t)th;
    s->map->tiles = calloc(cell_count(s->map), sizeof(rw_map_tile));
    if (!s->map->tiles) fail(s,RW_ALLOCATION);
}

static int parse(map_data *m, const void *data, size_t size, int tsx);

static int external_tileset(map_data *m, const char *source) {
    if (!m->read || !*source) return RW_NOT_FOUND;
    size_t len = strlen(source);
    char *path = malloc(len + 1);
    if (!path) return RW_ALLOCATION;
    memcpy(path,source,len + 1);
    for (char *p = path; *p; ++p) if (*p == '\\') *p = '/';
    const char *suffix[3] = {NULL,NULL,NULL};
    for (const char *p = path; *p; ++p) if (*p == '/' && p[1]) {
        suffix[0] = suffix[1]; suffix[1] = suffix[2]; suffix[2] = p + 1;
    }
    const char *candidates[] = {path, suffix[0], suffix[1], suffix[2]};
    int32_t status = RW_NOT_FOUND;
    for (size_t i = 0; i < 4 && status == RW_NOT_FOUND; ++i) {
        const char *p = candidates[i];
        if (!p || *p == '/' || strchr(p, ':') || !strcmp(p, "..") ||
            !strncmp(p, "../", 3) || strstr(p, "/../") || (strlen(p) >= 3 && !strcmp(p+strlen(p)-3,"/..")))
            continue;
        const void *bytes = NULL;
        size_t size = 0;
        status = m->read(m->context,p,&bytes,&size);
        if (status == RW_OK) {
            status = parse(m,bytes,size,1);
            break;
        }
    }
    free(path);
    return status;
}

static int tile_order(const void *a, const void *b) {
    uint32_t x = ((const tile_def *)a)->gid, y = ((const tile_def *)b)->gid;
    return x < y ? -1 : x > y;
}

static void tile_start(xml_state *s, const char **attrs) {
    uint32_t id;
    map_data *m = s->map;
    if (!number(attr(attrs,"id"),0x1fffffffu,&id) || id > 0x1fffffffu - m->first_gid) {
        fail(s,RW_INVALID); return;
    }
    if (m->defs_count == m->defs_capacity) {
        size_t cap = m->defs_capacity ? m->defs_capacity * 2u : 64u;
        if (cap <= m->defs_capacity || cap > SIZE_MAX / sizeof(tile_def)) { fail(s,RW_ALLOCATION); return; }
        tile_def *defs = realloc(m->defs,cap * sizeof(*defs));
        if (!defs) { fail(s,RW_ALLOCATION); return; }
        m->defs = defs; m->defs_capacity = cap;
    }
    m->defs[m->defs_count++] = (tile_def){m->first_gid + id, {RW_TILE_PRESENT,0}};
    s->tile_depth = s->depth;
}

static void property(rw_tile_properties *p, const char *name) {
    if (!(p->flags & RW_TILE_PRESENT)) return;
    if (eq(name,"unit") || eq(name,"customUnit") || eq(name,"showFog")) *p = (rw_tile_properties){0,0};
    else if (eq(name,"water")) p->flags |= RW_TILE_WATER;
    else if (eq(name,"water-bridge")) p->flags |= RW_TILE_BRIDGE;
    else if (eq(name,"lava")) p->flags |= RW_TILE_LAVA;
    else if (eq(name,"lava-cliff")) p->flags |= RW_TILE_LAVA | RW_TILE_CLIFF;
    else if (eq(name,"cliff") || eq(name,"cliff-soft")) p->flags |= RW_TILE_CLIFF;
    else if (eq(name,"large-cliff") || eq(name,"trees")) p->flags |= RW_TILE_LARGE_CLIFF;
    else if (eq(name,"res_pool")) p->flags |= RW_TILE_RESOURCE;
    else if (eq(name,"large-rock") || eq(name,"block-land")) p->cost = -1;
    else if (eq(name,"small-rock") && p->cost == 0) p->cost = 40;
}

static void XMLCALL start(void *ctx, const char *name, const char **attrs) {
    xml_state *s = ctx;
    map_data *m = s->map;
    ++s->depth;
    if (s->depth == 1) {
        if (!eq(name,s->tsx ? "tileset" : "map")) { fail(s,RW_INVALID); return; }
        s->root_seen = 1;
        if (s->tsx) s->tileset_depth = 1;
        else map_header(s,attrs);
    } else if (!s->tsx && s->depth == 2 && eq(name,"tileset")) {
        if (m->sorted || !number(attr(attrs,"firstgid"),0x1fffffffu,&m->first_gid) ||
            m->first_gid <= m->last_first_gid) { fail(s,RW_INVALID); return; }
        /* TSX 可能声明超出本地图分配区间的局部编号，下一组的 firstgid 截断上组。 */
        size_t kept = m->set_begin;
        for (size_t i = kept; i < m->defs_count; ++i)
            if (m->defs[i].gid < m->first_gid) m->defs[kept++] = m->defs[i];
        m->set_begin = m->defs_count = kept;
        m->last_first_gid = m->first_gid;
        const char *source = attr(attrs,"source");
        if (source) {
            int error = external_tileset(m,source);
            if (error != RW_OK) fail(s,error);
        } else s->tileset_depth = s->depth;
    } else if (s->tileset_depth && s->depth == s->tileset_depth+1 && eq(name,"tile")) {
        tile_start(s,attrs);
    } else if (s->tile_depth && s->depth == s->tile_depth+2 && eq(name,"property")) {
        property(&m->defs[m->defs_count-1].props,attr(attrs,"name"));
    } else if (!s->tsx && s->depth == 2 && eq(name,"layer")) {
        const char *layer = attr(attrs,"name");
        s->layer_index = name_eq(layer,"ground") ? 0 : (name_eq(layer,"items") || name_eq(layer,"objects")) ? 1 :
                         name_eq(layer,"pathingoverride") ? 2 : -1;
        if (s->layer_index < 0) return;
        uint32_t w, h;
        if (!number(attr(attrs,"width"),32766,&w) || !number(attr(attrs,"height"),32766,&h) ||
            w != (uint32_t)m->config.map_width || h != (uint32_t)m->config.map_height) { fail(s,RW_INVALID); return; }
        if (!m->sorted && m->defs_count) qsort(m->defs,m->defs_count,sizeof(tile_def),tile_order);
        m->sorted = 1;
        s->layer_depth = s->depth; s->layer_has_data = 0;
    } else if (s->layer_depth && s->depth == s->layer_depth+1 && eq(name,"data")) {
        const char *compression = attr(attrs,"compression");
        if (s->layer_has_data || !eq(attr(attrs,"encoding"),"base64")) { fail(s,RW_INVALID); return; }
        s->compression = !compression || !*compression ? 0 : eq(compression,"zlib") ? 15 :
                         eq(compression,"gzip") ? 31 : -1;
        if (s->compression < 0) { fail(s,RW_INVALID); return; }
        s->data_depth = s->depth; s->layer_has_data = 1;
        s->length = s->bits = s->accumulator = s->padding = 0;
    } else if (s->data_depth) fail(s,RW_INVALID);
}

static int base64_value(unsigned char ch) {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    return ch == '+' ? 62 : ch == '/' ? 63 : -1;
}

static void XMLCALL content(void *ctx, const char *text, int length) {
    xml_state *s = ctx;
    if (!s->data_depth) return;
    for (int i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)text[i];
        if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t') continue;
        if (ch == '=') {
            if (++s->padding > 2) { fail(s,RW_INVALID); return; }
            continue;
        }
        int digit = base64_value(ch);
        if (digit < 0 || s->padding) { fail(s,RW_INVALID); return; }
        s->accumulator = (s->accumulator << 6) | (uint32_t)digit;
        s->bits += 6;
        if (s->bits < 8) continue;
        s->bits -= 8;
        if (s->length == s->capacity) {
            size_t cap = s->capacity ? 2u * s->capacity : 4096u;
            if (cap <= s->capacity || cap > UINT_MAX) { fail(s,RW_INVALID); return; }
            uint8_t *buf = realloc(s->compressed,cap);
            if (!buf) { fail(s,RW_ALLOCATION); return; }
            s->compressed = buf; s->capacity = cap;
        }
        s->compressed[s->length++] = (uint8_t)(s->accumulator >> s->bits);
    }
}

static int finish_layer(xml_state *s) {
    map_data *m = s->map;
    size_t n = cell_count(m), size = n * 4u;
    if ((s->bits == 0 && s->padding != 0) || (s->bits == 2 && s->padding != 1) ||
        (s->bits == 4 && s->padding != 2) || s->bits == 6 || !s->length) return RW_INVALID;
    uint8_t *raw = s->compressed;
    if (s->compression) {
        raw = malloc(size);
        if (!raw) return RW_ALLOCATION;
        z_stream z = {0};
        z.next_in = s->compressed; z.avail_in = (uInt)s->length;
        z.next_out = raw; z.avail_out = (uInt)size;
        int status = inflateInit2(&z,s->compression);
        int ok = 0;
        if (status == Z_OK) {
            status = inflate(&z,Z_FINISH);
            ok = status == Z_STREAM_END && !z.avail_out && !z.avail_in;
            inflateEnd(&z);
        }
        if (!ok) { free(raw); return status == Z_MEM_ERROR ? RW_ALLOCATION : RW_INVALID; }
    } else if (s->length != size) return RW_INVALID;
    for (size_t i = 0; i < n; ++i) {
        uint8_t *b = raw + 4*i;
        uint32_t gid = b[0] | ((uint32_t)b[1]<<8) | ((uint32_t)b[2]<<16) | (((uint32_t)b[3]&31u)<<24);
        tile_def key = {gid,{0,0}};
        const tile_def *def = gid && m->defs_count ? bsearch(&key,m->defs,m->defs_count,sizeof(tile_def),tile_order) : NULL;
        rw_tile_properties props = def ? def->props : (rw_tile_properties){gid ? RW_TILE_PRESENT : 0,0};
        size_t width = (size_t)m->config.map_width;
        rw_map_tile *tile = &m->tiles[(i % width) * (size_t)m->config.map_height + i/width];
        if (!s->layer_index) tile->ground = props;
        else if (s->layer_index == 1) tile->item = props;
        else tile->override_tile = props;
    }
    if (s->compression) free(raw);
    return RW_OK;
}

static void XMLCALL end(void *ctx, const char *name) {
    xml_state *s = ctx;
    (void)name;
    if (s->error) return;
    if (s->depth == s->data_depth) {
        int result = finish_layer(s);
        if (result != RW_OK) { fail(s,result); return; }
        s->data_depth = 0;
    }
    if (s->depth == s->layer_depth) {
        if (!s->layer_has_data) { fail(s,RW_INVALID); return; }
        if (s->layer_index == 0) s->map->ground = 1;
        s->layer_depth = 0;
    }
    if (s->depth == s->tile_depth) s->tile_depth = 0;
    if (s->depth == s->tileset_depth) s->tileset_depth = 0;
    --s->depth;
}

static void XMLCALL doctype(void *ctx, const char *name, const char *sys, const char *pub, int internal) {
    (void)name; (void)sys; (void)pub; (void)internal;
    fail(ctx,RW_INVALID);
}

static int parse(map_data *m, const void *data, size_t size, int tsx) {
    if (!data || !size || size > INT_MAX) return RW_INVALID;
    xml_state s = {.map=m,.tsx=tsx,.parser=XML_ParserCreate(NULL)};
    if (!s.parser) return RW_ALLOCATION;
    XML_SetUserData(s.parser,&s);
    XML_SetElementHandler(s.parser,start,end);
    XML_SetCharacterDataHandler(s.parser,content);
    XML_SetStartDoctypeDeclHandler(s.parser,doctype);
    if (XML_Parse(s.parser,data,(int)size,1) != XML_STATUS_OK && !s.error)
        s.error = XML_GetErrorCode(s.parser) == XML_ERROR_NO_MEMORY ? RW_ALLOCATION : RW_INVALID;
    XML_ParserFree(s.parser);
    free(s.compressed);
    return s.error ? s.error : s.root_seen ? RW_OK : RW_INVALID;
}

int32_t rw_world_from_tmx(const void *xml, size_t size, rw_read_tileset reader,
                          void *context, uint32_t capacity, rw_world **result) {
    if (!result || !capacity) return RW_INVALID;
    map_data map = {.config={.capacity=capacity},.read=reader,.context=context};
    int status = parse(&map,xml,size,0);
    rw_world *world = NULL;
    if (status == RW_OK && !map.ground) status = RW_INVALID;
    if (status == RW_OK) status = rw_world_create(&map.config,&world);
    if (status == RW_OK) status = rw_world_set_map_tiles(world,map.tiles,(uint32_t)cell_count(&map));
    if (status == RW_OK) *result = world;
    else rw_world_destroy(world);
    free(map.tiles); free(map.defs);
    return status;
}
