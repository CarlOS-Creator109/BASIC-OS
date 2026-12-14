/* wtkcore.c - WTK dentro del kernel (kapi 19): el kit de ventanas de sys/wtk.h compilado UNA vez aqui. Los programas
 * (apps de /SYS y .BIN de la tienda) traen solo su estado (struct wt_inst) y llaman por K->wtk: pesan menos, se ven
 * todos igual y un arreglo en WTK les llega a todos sin recompilar. Cada llamada empieza con use(&su_estado); los
 * avisos del escritorio (frame, key, mouse...) saben de quien son por c->priv. */
#define WTK_CORE
#include "sys/wtk.h"

extern const struct kapi kernel_api;

static void wtk_use(struct wt_inst *i) { wt_cur = i; K = wt_k = &kernel_api; }

const struct wtk_api wtk_core = {
    WTK_VER, sizeof(struct wt_inst), wtk_use, &wt_ev,
    wt_label, wt_button, wt_check, wt_input, wt_list, wt_progress, wt_box, wt_canvas,
    wt_menu, wt_anchor, wt_text, wt_color, wt_show, wt_enable, wt_items, wt_focus, wt_redraw, wt_background,
    wt_msg, wt_title, wt_close, wt_on_tick, wt_on_key, wt_keys, wt_on_close, wt_on_resize,
    wt_width, wt_height, wt_top, wt_window,
    wt_slider, wt_radio, wt_textview, wt_textsrc, wt_move, wt_list_icons, wt_ctx
};

const unsigned wtk_core_size = sizeof wtk_core;    /* smp.c: cuantas entradas tiene la tabla (para las puertas del candado) */
