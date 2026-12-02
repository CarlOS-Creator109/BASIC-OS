/* bos_image.c - PNG y JPEG para NetSurf en BASIC-OS, con stb_image (dominio publico, tools/netsurf/stb_image.h)
 * en lugar de libpng/libjpeg. Se decodifica la imagen completa cuando la cache de imagenes la pide. */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ASSERT(x) ((void)0)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "utils/utils.h"
#include "utils/messages.h"
#include "utils/nsurl.h"
#include "netsurf/bitmap.h"
#include "netsurf/content.h"
#include "content/llcache.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "desktop/gui_internal.h"
#include "desktop/bitmap.h"
#include "image/image_cache.h"

static nserror bosimg_create(const content_handler *handler, lwc_string *imime_type,
                             const struct http_parameter *params, llcache_handle *llcache,
                             const char *fallback_charset, bool quirks, struct content **c)
{
    struct content *img = calloc(1, sizeof(struct content));
    nserror e;
    if (!img) return NSERROR_NOMEM;
    e = content__init(img, handler, imime_type, params, llcache, fallback_charset, quirks);
    if (e != NSERROR_OK) { free(img); return e; }
    *c = img;
    return NSERROR_OK;
}

/* la cache de imagenes llama a esto cuando hace falta dibujarla */
static struct bitmap *bosimg_cache_convert(struct content *c)
{
    const uint8_t *data;
    size_t size;
    int w, h, n, y;
    unsigned char *rgba;
    struct bitmap *bm;
    uint8_t *px;
    size_t stride;
    bool opaque;

    data = content__get_source_data(c, &size);
    rgba = stbi_load_from_memory(data, (int)size, &w, &h, &n, 4);
    if (!rgba) return NULL;
    bm = guit->bitmap->create(w, h, BITMAP_NONE);
    if (!bm) { stbi_image_free(rgba); return NULL; }
    px = guit->bitmap->get_buffer(bm);
    if (!px) { guit->bitmap->destroy(bm); stbi_image_free(rgba); return NULL; }
    stride = guit->bitmap->get_rowstride(bm);
    for (y = 0; y < h; y++)
        memcpy(px + (size_t)y * stride, rgba + (size_t)y * w * 4, (size_t)w * 4);
    stbi_image_free(rgba);

    opaque = bitmap_test_opaque(bm);
    guit->bitmap->set_opaque(bm, opaque);
    bitmap_format_to_client(bm, &(bitmap_fmt_t) { .layout = BITMAP_LAYOUT_R8G8B8A8, .pma = false });
    guit->bitmap->modified(bm);
    return bm;
}

static bool bosimg_convert(struct content *c)
{
    const uint8_t *data;
    size_t size;
    int w, h, n;
    union content_msg_data msg;

    data = content__get_source_data(c, &size);
    if (!stbi_info_from_memory(data, (int)size, &w, &h, &n)) {
        msg.errordata.errorcode = NSERROR_UNKNOWN;
        msg.errordata.errormsg = "imagen no valida";
        content_broadcast(c, CONTENT_MSG_ERROR, &msg);
        return false;
    }
    c->width = w;
    c->height = h;
    c->size = (size_t)w * h * 4;
    image_cache_add(c, NULL, bosimg_cache_convert);
    content_set_ready(c);
    content_set_done(c);
    content_set_status(c, "");
    return true;
}

static nserror bosimg_clone(const struct content *old, struct content **newc)
{
    struct content *c = calloc(1, sizeof(struct content));
    nserror e;
    if (!c) return NSERROR_NOMEM;
    e = content__clone(old, c);
    if (e != NSERROR_OK) { content_destroy(c); return e; }
    if ((old->status == CONTENT_STATUS_READY || old->status == CONTENT_STATUS_DONE) && !bosimg_convert(c)) {
        content_destroy(c);
        return NSERROR_CLONE_FAILED;
    }
    *newc = c;
    return NSERROR_OK;
}

static const content_handler bosimg_content_handler = {
    .create = bosimg_create,
    .data_complete = bosimg_convert,
    .destroy = image_cache_destroy,
    .redraw = image_cache_redraw,
    .clone = bosimg_clone,
    .get_internal = image_cache_get_internal,
    .type = image_cache_content_type,
    .is_opaque = image_cache_is_opaque,
    .no_share = false,
};

static const char *bosimg_types[] = {
    "image/png", "image/x-png", "image/jpeg", "image/jpg", "image/pjpeg"
};

CONTENT_FACTORY_REGISTER_TYPES(bosimg, bosimg_types, bosimg_content_handler);
