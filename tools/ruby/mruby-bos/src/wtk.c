/* wtk.c - WTK (el kit de ventanas del kernel) desde Ruby: modulo WTK de mruby (0007)
 *
 *   WTK.ventana("HOLA", 320, 200) do |v|          # se llama al abrirse la ventana: aqui se ponen los controles
 *     v.etiqueta 10, 10, "HOLA DESDE RUBY"
 *     v.boton(10, 40, 100, 26, "OK") { v.cerrar }
 *   end                                            # vuelve cuando se cierra la ventana (X, Esc o v.cerrar)
 *
 * Los controles devuelven su numero (id) para cambiarlos despues: v.texto(id, "otro"), v.valor(id), v.valor(id, 5),
 * v.mostrar(id, false), v.activo(id, false), v.ancla(id, :ancho, :alto, :derecha, :abajo). La lista entera de
 * metodos (y sus nombres en ingles) esta en mrblib/bos.rb y en docs/RUBY-WTK.md.
 *
 * Como funciona: el programa de Ruby corre dentro de una TERMINAL del escritorio. WTK.ventana publica la ventana
 * (K->wtk) y se queda esperando con K->sleep; mientras tanto el escritorio sigue vivo (K->sleep le da sus turnos) y
 * abre la ventana (sys/gui.c la toma con wm_take porque BASIC esta ocupado). Los avisos de WTK (clic, Enter...)
 * llegan a las funciones de aqui, que llaman al bloque de Ruby que toca. Una ventana por programa.
 *
 * Al volver del kernel hay que dejar FS y SSE como los quiere musl (bos_after_kernel, ver bos.c): por eso cada
 * llamada a WTK y cada aviso que llega del escritorio pasa por KW() o por entrar(). */
#include <string.h>
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>
#include "sys/wtk.h"                    /* trae su propio K (static): se llena en bos_wtk_init */

void bos_after_kernel(void);
#define KW(x) do { x; bos_after_kernel(); } while (0)
static void entrar(void) { bos_after_kernel(); }

static mrb_state *R;                    /* el interprete (uno solo) */
static mrb_value guardados;             /* Array de Ruby con todos los bloques: que el GC no los tire */
static mrb_value v_obj;                 /* el objeto Ventana que se le pasa a los bloques */
static mrb_value bloque_armar, bloque_tecla, bloque_cada, bloque_cerrar, bloque_tam;
static mrb_value bloques[WT_MAX];       /* el de cada control (por id) */
static mrb_value bloques_clic[WT_MAX];  /* lienzo: el del raton */
static mrb_value bloques_menu[WT_MENUS];
static int vals[WT_MAX];                /* casillas, listas, deslizadores, barras */
static int grupos[8];                   /* radios: el valor elegido de cada grupo */
static int tipo_de[WT_MAX];
static char *bufs[WT_MAX];              /* cajas de texto y visores: memoria de mruby, se suelta al cerrar */
static const char **listas[WT_MAX];
static int nlista[WT_MAX];
static int abierta, cerrada, cada_ms, en_uso;
static unsigned cada_ult;
static mrb_value error_pendiente;       /* una excepcion en un bloque: se cierra la ventana y se lanza al volver */
static const struct surf *lienzo;       /* solo mientras se dibuja un lienzo */
static int lienzo_w, lienzo_h;

static void guarda(mrb_value v) { if (!mrb_nil_p(v)) mrb_ary_push(R, guardados, v); }

/* llamar a un bloque de Ruby desde un aviso, sin dejar que una excepcion salte por encima del escritorio */
struct llamada { mrb_value blk; int argc; mrb_value argv[3]; };
static mrb_value llama_cuerpo(mrb_state *mrb, void *ud)
{
    struct llamada *l = (struct llamada *)ud;
    return mrb_funcall_argv(mrb, l->blk, mrb_intern_lit(mrb, "call"), l->argc, l->argv);
}
static mrb_value llama(mrb_value blk, int argc, mrb_value a0, mrb_value a1, mrb_value a2)
{
    struct llamada l;
    mrb_bool err = 0;
    mrb_value r;
    int ai;
    if (mrb_nil_p(blk) || !mrb_nil_p(error_pendiente)) return mrb_nil_value();
    ai = mrb_gc_arena_save(R);
    l.blk = blk; l.argc = argc; l.argv[0] = a0; l.argv[1] = a1; l.argv[2] = a2;
    r = mrb_protect_error(R, llama_cuerpo, &l, &err);
    if (err) {                                          /* se guarda y la ventana se cierra */
        error_pendiente = r;
        mrb_gc_register(R, r);
        if (abierta) KW(wt_close());
        r = mrb_nil_value();
    }
    mrb_gc_arena_restore(R, ai);
    return r;
}
#define NIL mrb_nil_value()
#define INT(n) mrb_fixnum_value(n)

/* ---- avisos de WTK ---- */
static void aviso(int id)
{
    entrar();
    if (id < 0 || id >= WT_MAX) return;
    switch (tipo_de[id]) {
    case WT_CHECK:   llama(bloques[id], 1, mrb_bool_value(vals[id] != 0), NIL, NIL); break;
    case WT_SLIDER:  llama(bloques[id], 1, INT(vals[id]), NIL, NIL); break;
    case WT_LIST:                                       /* bloque(i, :abrir o :cambio) */
        llama(bloques[id], 2, INT(vals[id]), mrb_symbol_value(mrb_intern_cstr(R, wt_ev == WT_EV_ACTIVATE ? "abrir" : "cambio")), NIL);
        break;
    case WT_INPUT:
        if (wt_ev == WT_EV_ACTIVATE) llama(bloques[id], 1, mrb_str_new_cstr(R, bufs[id] ? bufs[id] : ""), NIL, NIL);
        break;
    case WT_RADIO:   llama(bloques[id], 1, INT(grupos[vals[id] & 7]), NIL, NIL); break;
    default:         llama(bloques[id], 0, NIL, NIL, NIL); break;
    }
    entrar();
}
static void armar(void)
{
    entrar();
    abierta = 1;
    llama(bloque_armar, 1, v_obj, NIL, NIL);
    entrar();
}
static void al_cerrar(void)
{
    entrar();
    llama(bloque_cerrar, 0, NIL, NIL, NIL);
    abierta = 0;
    cerrada = 1;
    entrar();
}
static int al_tecla(int k)
{
    mrb_value r;
    entrar();
    if (k == 27 && mrb_nil_p(bloque_tecla)) { KW(wt_close()); return 1; }   /* Esc cierra, si el programa no lo quiere */
    r = llama(bloque_tecla, 1, INT(k), NIL, NIL);
    entrar();
    return mrb_test(r) ? 1 : 0;
}
static void al_tic(void)
{
    entrar();
    if (!mrb_nil_p(bloque_cada) && K->ms() - cada_ult >= (unsigned)cada_ms) {
        cada_ult = K->ms();
        llama(bloque_cada, 0, NIL, NIL, NIL);
    }
    entrar();
}
static void al_tam(int w, int h)
{
    entrar();
    llama(bloque_tam, 2, INT(w), INT(h), NIL);
    entrar();
}
static void dibuja(struct surf *S, int w, int h)
{
    int id;
    entrar();
    /* que lienzo es: WTK no lo dice, se busca por la superficie (el primero cuyo tamano coincide y esta a la vista) */
    for (id = 0; id < WT_MAX; id++)
        if (tipo_de[id] == WT_CANVAS && !mrb_nil_p(bloques[id]) && wt_me.w[id].rw == w && wt_me.w[id].rh == h &&
            !(wt_me.w[id].flags & WT_HIDDEN)) break;
    if (id < WT_MAX) {
        lienzo = S; lienzo_w = w; lienzo_h = h;
        llama(bloques[id], 1, mrb_obj_value(mrb_class_get_under(R, mrb_module_get(R, "WTK"), "Lienzo")), NIL, NIL);
        lienzo = 0;
    }
    entrar();
}
static void clic(int id, int x, int y, int btn)
{
    entrar();
    if (id >= 0 && id < WT_MAX) llama(bloques_clic[id], 3, INT(x), INT(y), INT(btn));
    entrar();
}
#define MENU_CB(n) static void menu##n(int i) { entrar(); llama(bloques_menu[n], 1, INT(i), NIL, NIL); entrar(); }
MENU_CB(0) MENU_CB(1) MENU_CB(2) MENU_CB(3) MENU_CB(4) MENU_CB(5) MENU_CB(6) MENU_CB(7)
static void (*const menus_cb[WT_MENUS])(int) = { menu0, menu1, menu2, menu3, menu4, menu5, menu6, menu7 };
static int nmenus;

/* ---- WTK.ventana(titulo, ancho, alto, redimensionable = false) { |v| ... } ---- */
static void limpiar(void)
{
    int i;
    for (i = 0; i < WT_MAX; i++) {
        if (bufs[i]) mrb_free(R, bufs[i]);
        if (listas[i]) {
            int k;
            for (k = 0; k < nlista[i]; k++) mrb_free(R, (void *)listas[i][k]);
            mrb_free(R, (void *)listas[i]);
        }
        bufs[i] = 0; listas[i] = 0; nlista[i] = 0; tipo_de[i] = 0; vals[i] = 0;
        bloques[i] = bloques_clic[i] = NIL;
    }
    for (i = 0; i < WT_MENUS; i++) bloques_menu[i] = NIL;
    bloque_armar = bloque_tecla = bloque_cada = bloque_cerrar = bloque_tam = NIL;
    nmenus = 0;
    memset(grupos, 0, sizeof grupos);
    mrb_ary_clear(R, guardados);
}
static mrb_value w_ventana(mrb_state *mrb, mrb_value self)
{
    char *t;
    mrb_int w, h;
    mrb_bool rs = 0;
    mrb_value blk, e;
    int r;
    (void)self;
    mrb_get_args(mrb, "zii|b&", &t, &w, &h, &rs, &blk);
    if (mrb_nil_p(blk)) mrb_raise(mrb, E_ARGUMENT_ERROR, "WTK.ventana necesita un bloque: WTK.ventana(\"T\", 300, 200) { |v| ... }");
    if (K->ver < 19 || !K->wtk) mrb_raise(mrb, E_RUNTIME_ERROR, "este kernel no tiene WTK (hace falta kapi 19)");
    if (!K->gui_active || !K->gui_active()) mrb_raise(mrb, E_RUNTIME_ERROR, "abre el escritorio (DESKTOP) y corre el programa en una TERMINAL");
    if (en_uso) mrb_raise(mrb, E_RUNTIME_ERROR, "ya hay una ventana abierta (una por programa)");
    limpiar();
    bloque_armar = blk; guarda(blk);
    error_pendiente = NIL;
    v_obj = mrb_obj_new(mrb, mrb_class_get_under(mrb, mrb_module_get(mrb, "WTK"), "Ventana"), 0, 0);
    guarda(v_obj);
    cerrada = 0; abierta = 0;
    memset(&wt_me, 0, sizeof wt_me);
    en_uso = 1;
    KW(wt_on_close(al_cerrar));                        /* X, Esc o v.cerrar: aqui se entera el bucle de abajo */
    KW(wt_on_key(al_tecla));                           /* Esc cierra (si el programa no quiere las teclas) */
    KW(r = wt_window(t, (int)w, (int)h, rs ? 1 : 0, armar));
    if (r != MOD_WINAPP) { en_uso = 0; mrb_raise(mrb, E_RUNTIME_ERROR, "WTK no pudo crear la ventana"); }
    /* el escritorio la abre y la atiende mientras aqui se espera */
    {
        unsigned t0 = K->ms();
        while (!cerrada) {
            int esc;
            KW(K->sleep(10));
            KW(esc = K->esc());
            if (esc && abierta) KW(wt_close());            /* Esc en la terminal (o BREAK): cerrar */
            if (!abierta && !cerrada && K->ms() - t0 > 5000) {
                cerrada = 1;                               /* nadie la abrio: no hay escritorio que la tome */
                en_uso = 0;
                mrb_raise(mrb, E_RUNTIME_ERROR, "el escritorio no abrio la ventana (actualiza GUI.SYS)");
            }
        }
    }
    e = error_pendiente;
    error_pendiente = NIL;
    en_uso = 0;
    limpiar();
    if (!mrb_nil_p(e)) { mrb_gc_unregister(mrb, e); mrb_exc_raise(mrb, e); }
    return mrb_nil_value();
}

/* ---- metodos de la Ventana (el objeto v) ---- */
static int alta(int id, int tipo, mrb_value blk)
{
    if (id < 0 || id >= WT_MAX) { mrb_state *mrb = R; mrb_raise(mrb, E_RUNTIME_ERROR, "demasiados controles (64 por ventana)"); };
    tipo_de[id] = tipo;
    bloques[id] = blk;
    guarda(blk);
    return id;
}
#define SOLO_ARMANDO() do { if (!abierta) mrb_raise(mrb, E_RUNTIME_ERROR, "los controles se ponen dentro del bloque de WTK.ventana"); } while (0)

static mrb_value v_etiqueta(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y; char *t; int id;
    (void)self; mrb_get_args(mrb, "iiz", &x, &y, &t); SOLO_ARMANDO();
    KW(id = wt_label((int)x, (int)y, t));
    return INT(alta(id, WT_LABEL, NIL));
}
static mrb_value v_boton(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h; char *t; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iiiiz&", &x, &y, &w, &h, &t, &blk); SOLO_ARMANDO();
    KW(id = wt_button((int)x, (int)y, (int)w, (int)h, t, aviso));
    return INT(alta(id, WT_BUTTON, blk));
}
static mrb_value v_casilla(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y; char *t; mrb_bool on = 0; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iiz|b&", &x, &y, &t, &on, &blk); SOLO_ARMANDO();
    if (wt_me.n >= WT_MAX) mrb_raise(mrb, E_RUNTIME_ERROR, "demasiados controles (64 por ventana)");
    KW(id = wt_check((int)x, (int)y, t, &vals[wt_me.n], aviso));   /* su valor: vals[] del id que le toca */
    if (id >= 0 && id < WT_MAX) vals[id] = on ? 1 : 0;
    return INT(alta(id, WT_CHECK, blk));
}
static mrb_value v_radio(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, g, v; char *t; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iizii&", &x, &y, &t, &g, &v, &blk); SOLO_ARMANDO();
    g &= 7;
    KW(id = wt_radio((int)x, (int)y, t, &grupos[g], (int)v, aviso));
    vals[id] = (int)g;
    return INT(alta(id, WT_RADIO, blk));
}
static char *copia(mrb_state *mrb, const char *s, int max)
{
    int n = (int)strlen(s);
    char *b = (char *)mrb_malloc(mrb, (size_t)(max > n ? max : n) + 1);
    memcpy(b, s, (size_t)n + 1);
    return b;
}
static mrb_value v_caja(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, max = 127; char *t = ""; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iii|zi&", &x, &y, &w, &t, &max, &blk); SOLO_ARMANDO();
    if (max < 1) max = 1;
    if (max > 1023) max = 1023;
    {
        char *b = copia(mrb, t, (int)max + 1);
        b[max] = 0;
        KW(id = wt_input((int)x, (int)y, (int)w, b, (int)max + 1, aviso));
        if (id >= 0 && id < WT_MAX) bufs[id] = b; else mrb_free(mrb, b);
    }
    return INT(alta(id, WT_INPUT, blk));
}
static void pon_items(mrb_state *mrb, int id, mrb_value ary)
{
    int i, n = (int)RARRAY_LEN(ary);
    const char **it;
    if (n > 1000) n = 1000;
    it = (const char **)mrb_malloc(mrb, sizeof(char *) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
        mrb_value s = mrb_obj_as_string(mrb, mrb_ary_ref(mrb, ary, i));
        it[i] = copia(mrb, mrb_str_to_cstr(mrb, s), 0);
    }
    if (listas[id]) {                                     /* la de antes se suelta */
        int k;
        for (k = 0; k < nlista[id]; k++) mrb_free(mrb, (void *)listas[id][k]);
        mrb_free(mrb, (void *)listas[id]);
    }
    listas[id] = it; nlista[id] = n;
    if (vals[id] >= n) vals[id] = n - 1;
    KW(wt_items(id, it, n));
}
static mrb_value v_lista(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h; mrb_value ary, blk; int id;
    (void)self; mrb_get_args(mrb, "iiiiA&", &x, &y, &w, &h, &ary, &blk); SOLO_ARMANDO();
    KW(id = wt_list((int)x, (int)y, (int)w, (int)h, 0, 0, &vals[wt_me.n], aviso));
    if (id >= 0 && id < WT_MAX) { vals[id] = -1; pon_items(mrb, id, ary); }
    return INT(alta(id, WT_LIST, blk));
}
static mrb_value v_barra(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, max = 100; int id;
    (void)self; mrb_get_args(mrb, "iiii|i", &x, &y, &w, &h, &max); SOLO_ARMANDO();
    KW(id = wt_progress((int)x, (int)y, (int)w, (int)h, &vals[wt_me.n], (int)max));
    return INT(alta(id, WT_PROGRESS, NIL));
}
static mrb_value v_deslizador(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, max = 100, ini = 0; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iiii|ii&", &x, &y, &w, &h, &max, &ini, &blk); SOLO_ARMANDO();
    KW(id = wt_slider((int)x, (int)y, (int)w, (int)h, &vals[wt_me.n], (int)max, aviso));
    if (id >= 0 && id < WT_MAX) vals[id] = (int)ini;
    return INT(alta(id, WT_SLIDER, blk));
}
static mrb_value v_marco(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h; char *t = ""; int id;
    (void)self; mrb_get_args(mrb, "iiii|z", &x, &y, &w, &h, &t); SOLO_ARMANDO();
    KW(id = wt_box((int)x, (int)y, (int)w, (int)h, t));
    return INT(alta(id, WT_BOX, NIL));
}
static mrb_value v_visor(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h; char *t = ""; int id;
    (void)self; mrb_get_args(mrb, "iiii|z", &x, &y, &w, &h, &t); SOLO_ARMANDO();
    {
        char *b = copia(mrb, t, 0);
        KW(id = wt_textview((int)x, (int)y, (int)w, (int)h, b));
        if (id >= 0 && id < WT_MAX) { bufs[id] = b; KW(wt_textsrc(id, b)); } else mrb_free(mrb, b);
    }
    return INT(alta(id, WT_TEXTVIEW, NIL));
}
static mrb_value v_lienzo(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h; mrb_value blk; int id;
    (void)self; mrb_get_args(mrb, "iiii&", &x, &y, &w, &h, &blk); SOLO_ARMANDO();
    KW(id = wt_canvas((int)x, (int)y, (int)w, (int)h, dibuja, clic));
    return INT(alta(id, WT_CANVAS, blk));
}
/* v.al_clic(id) { |x, y, botones| }  (lienzo: el raton; con v.ancla(id, :raton) tambien sin botones) */
static mrb_value v_al_clic(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_value blk;
    (void)self; mrb_get_args(mrb, "i&", &id, &blk);
    if (id < 0 || id >= WT_MAX || tipo_de[id] != WT_CANVAS) mrb_raise(mrb, E_ARGUMENT_ERROR, "al_clic es para un lienzo");
    bloques_clic[id] = blk; guarda(blk);
    return self;
}
static mrb_value v_menu(mrb_state *mrb, mrb_value self)
{
    char *t; mrb_value ary, blk; int n;
    (void)self; mrb_get_args(mrb, "zA&", &t, &ary, &blk); SOLO_ARMANDO();
    if (nmenus >= WT_MENUS) mrb_raise(mrb, E_RUNTIME_ERROR, "8 menus como mucho");
    n = nmenus++;
    {
        int i, k = (int)RARRAY_LEN(ary);
        const char **it;
        if (k > 16) k = 16;
        it = (const char **)mrb_malloc(mrb, sizeof(char *) * (size_t)(k ? k : 1));
        for (i = 0; i < k; i++) it[i] = copia(mrb, mrb_str_to_cstr(mrb, mrb_obj_as_string(mrb, mrb_ary_ref(mrb, ary, i))), 0);
        /* se guardan como si fueran de un control que no existe (WT_MAX - 1 - n) para soltarlos al cerrar */
        listas[WT_MAX - 1 - n] = it; nlista[WT_MAX - 1 - n] = k;
        bloques_menu[n] = blk; guarda(blk);
        KW(wt_menu(t, it, k, menus_cb[n]));
    }
    return INT(n);
}

/* cambiar controles */
static int id_ok(mrb_state *mrb, mrb_int id)
{
    if (id < 0 || id >= WT_MAX || !tipo_de[id]) mrb_raisef(mrb, E_ARGUMENT_ERROR, "no hay control %d", (int)id);
    return (int)id;
}
static mrb_value v_texto(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_value s = mrb_nil_value(); int i, n;
    (void)self; n = mrb_get_args(mrb, "i|S", &id, &s); i = id_ok(mrb, id);
    if (n < 2) {                                            /* leer */
        if (tipo_de[i] == WT_INPUT || tipo_de[i] == WT_TEXTVIEW) return mrb_str_new_cstr(mrb, bufs[i] ? bufs[i] : "");
        return mrb_str_new_cstr(mrb, wt_me.w[i].text);
    }
    if (tipo_de[i] == WT_INPUT) {
        int max = wt_me.w[i].max - 1, l = (int)RSTRING_LEN(s);
        if (l > max) l = max;
        memcpy(bufs[i], RSTRING_PTR(s), (size_t)l); bufs[i][l] = 0;
        KW(wt_redraw());
    } else if (tipo_de[i] == WT_TEXTVIEW) {
        char *b = copia(mrb, mrb_str_to_cstr(mrb, s), 0);
        KW(wt_textsrc(i, b));
        if (bufs[i]) mrb_free(mrb, bufs[i]);
        bufs[i] = b;
    } else KW(wt_text(i, mrb_str_to_cstr(mrb, s)));
    return s;
}
static mrb_value v_valor(mrb_state *mrb, mrb_value self)
{
    mrb_int id, v = 0; int i, n;
    (void)self; n = mrb_get_args(mrb, "i|i", &id, &v); i = id_ok(mrb, id);
    if (tipo_de[i] == WT_RADIO) {
        if (n < 2) return INT(grupos[vals[i] & 7]);
        grupos[vals[i] & 7] = (int)v;
    } else {
        if (n < 2) return tipo_de[i] == WT_CHECK ? mrb_bool_value(vals[i] != 0) : INT(vals[i]);
        vals[i] = (int)v;
    }
    KW(wt_redraw());
    return INT(v);
}
static mrb_value v_items(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_value ary; int i;
    (void)self; mrb_get_args(mrb, "iA", &id, &ary); i = id_ok(mrb, id);
    if (tipo_de[i] != WT_LIST) mrb_raise(mrb, E_ARGUMENT_ERROR, "items es para una lista");
    pon_items(mrb, i, ary);
    return ary;
}
static mrb_value v_mostrar(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_bool on = 1;
    (void)self; mrb_get_args(mrb, "i|b", &id, &on);
    KW(wt_show(id_ok(mrb, id), on));
    return self;
}
static mrb_value v_activo(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_bool on = 1;
    (void)self; mrb_get_args(mrb, "i|b", &id, &on);
    KW(wt_enable(id_ok(mrb, id), on));
    return self;
}
static mrb_value v_color(mrb_state *mrb, mrb_value self)
{
    mrb_int id, fg, bg = -1;
    (void)self; mrb_get_args(mrb, "ii|i", &id, &fg, &bg);
    KW(wt_color(id_ok(mrb, id), (int)fg, (int)bg));
    return self;
}
static mrb_value v_foco(mrb_state *mrb, mrb_value self)
{
    mrb_int id;
    (void)self; mrb_get_args(mrb, "i", &id);
    KW(wt_focus(id_ok(mrb, id)));
    return self;
}
static mrb_value v_mover(mrb_state *mrb, mrb_value self)
{
    mrb_int id, x, y, w, h;
    (void)self; mrb_get_args(mrb, "iiiii", &id, &x, &y, &w, &h);
    KW(wt_move(id_ok(mrb, id), (int)x, (int)y, (int)w, (int)h));
    return self;
}
/* v.ancla(id, :ancho, :alto, :derecha, :abajo, :raton) */
static mrb_value v_ancla(mrb_state *mrb, mrb_value self)
{
    mrb_int id; mrb_value *a; mrb_int n; int f = 0, i;
    (void)self; mrb_get_args(mrb, "i*", &id, &a, &n);
    for (i = 0; i < n; i++) {
        const char *s = mrb_sym_name(mrb, mrb_obj_to_sym(mrb, a[i]));
        if (!strcmp(s, "ancho") || !strcmp(s, "width")) f |= WT_FILLW;
        else if (!strcmp(s, "alto") || !strcmp(s, "height")) f |= WT_FILLH;
        else if (!strcmp(s, "derecha") || !strcmp(s, "right")) f |= WT_RIGHT;
        else if (!strcmp(s, "abajo") || !strcmp(s, "bottom")) f |= WT_BOTTOM;
        else if (!strcmp(s, "raton") || !strcmp(s, "mouse")) f |= WT_MOVES;
        else mrb_raisef(mrb, E_ARGUMENT_ERROR, "ancla: no conozco :%s (ancho, alto, derecha, abajo, raton)", s);
    }
    KW(wt_anchor(id_ok(mrb, id), f));
    return self;
}
static mrb_value v_redibujar(mrb_state *mrb, mrb_value self) { (void)mrb; KW(wt_redraw()); return self; }
static mrb_value v_aviso(mrb_state *mrb, mrb_value self)
{
    char *t;
    mrb_get_args(mrb, "z", &t);
    KW(wt_msg(t));
    return self;
}
static mrb_value v_titulo(mrb_state *mrb, mrb_value self)
{
    char *t;
    mrb_get_args(mrb, "z", &t);
    KW(wt_title(t));
    return self;
}
static mrb_value v_fondo(mrb_state *mrb, mrb_value self)
{
    mrb_int c;
    mrb_get_args(mrb, "i", &c);
    KW(wt_background((int)c));
    return self;
}
static mrb_value v_cerrar(mrb_state *mrb, mrb_value self) { (void)mrb; if (abierta) KW(wt_close()); return self; }
static mrb_value v_tamano(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_ary_new_capa(mrb, 2);
    int w, h;
    (void)self;
    KW(w = wt_width()); KW(h = wt_height());
    mrb_ary_push(mrb, a, INT(w)); mrb_ary_push(mrb, a, INT(h));
    return a;
}
static mrb_value v_al_tecla(mrb_state *mrb, mrb_value self)
{
    mrb_value blk; mrb_get_args(mrb, "&", &blk);
    bloque_tecla = blk; guarda(blk); KW(wt_on_key(al_tecla));
    return self;
}
static mrb_value v_cada(mrb_state *mrb, mrb_value self)
{
    mrb_int ms; mrb_value blk; mrb_get_args(mrb, "i&", &ms, &blk);
    cada_ms = ms < 1 ? 1 : (int)ms; cada_ult = K->ms();
    bloque_cada = blk; guarda(blk); KW(wt_on_tick(al_tic));
    return self;
}
static mrb_value v_al_cerrar(mrb_state *mrb, mrb_value self)
{
    mrb_value blk; mrb_get_args(mrb, "&", &blk);
    bloque_cerrar = blk; guarda(blk);
    return self;
}
static mrb_value v_al_cambiar_tamano(mrb_state *mrb, mrb_value self)
{
    mrb_value blk; mrb_get_args(mrb, "&", &blk);
    bloque_tam = blk; guarda(blk); KW(wt_on_resize(al_tam));
    return self;
}

/* ---- WTK::Lienzo: solo dentro del bloque de un lienzo ---- */
#define LZ() do { if (!lienzo) mrb_raise(mrb, E_RUNTIME_ERROR, "solo se dibuja dentro del bloque del lienzo"); } while (0)
static mrb_value l_rect(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, c; (void)self; mrb_get_args(mrb, "iiiii", &x, &y, &w, &h, &c); LZ();
    s_rect(lienzo, (int)x, (int)y, (int)w, (int)h, (int)c);
    return self;
}
static mrb_value l_marco(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, c; (void)self; mrb_get_args(mrb, "iiiii", &x, &y, &w, &h, &c); LZ();
    s_frame(lienzo, (int)x, (int)y, (int)w, (int)h, (int)c);
    return self;
}
static mrb_value l_punto(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, c; (void)self; mrb_get_args(mrb, "iii", &x, &y, &c); LZ();
    s_px(lienzo, (int)x, (int)y, (int)c);
    return self;
}
static mrb_value l_linea(mrb_state *mrb, mrb_value self)
{
    mrb_int x0, y0, x1, y1, c; int dx, dy, sx, sy, e, n = 0;
    (void)self; mrb_get_args(mrb, "iiiii", &x0, &y0, &x1, &y1, &c); LZ();
    dx = x1 > x0 ? (int)(x1 - x0) : (int)(x0 - x1); sx = x0 < x1 ? 1 : -1;
    dy = y1 > y0 ? (int)(y0 - y1) : (int)(y1 - y0); sy = y0 < y1 ? 1 : -1;
    e = dx + dy;
    for (;;) {
        int e2;
        s_px(lienzo, (int)x0, (int)y0, (int)c);
        if ((x0 == x1 && y0 == y1) || ++n > 20000) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
    return self;
}
static mrb_value l_circulo(mrb_state *mrb, mrb_value self)
{
    mrb_int cx, cy, r, c; mrb_bool lleno = 0; int x, y;
    (void)self; mrb_get_args(mrb, "iiii|b", &cx, &cy, &r, &c, &lleno); LZ();
    for (y = -(int)r; y <= r; y++)
        for (x = -(int)r; x <= r; x++) {
            int d = x * x + y * y;
            if (d <= r * r && (lleno || d > (r - 1) * (r - 1))) s_px(lienzo, (int)cx + x, (int)cy + y, (int)c);
        }
    return self;
}
static mrb_value l_texto(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, fg, bg = -1; char *t; (void)self; mrb_get_args(mrb, "iizi|i", &x, &y, &t, &fg, &bg); LZ();
    s_text(lienzo, (int)x, (int)y, t, (int)fg, (int)bg);
    return self;
}
static mrb_value l_limpiar(mrb_state *mrb, mrb_value self)
{
    mrb_int c = C_BLACK; (void)self; mrb_get_args(mrb, "|i", &c); LZ();
    s_rect(lienzo, 0, 0, lienzo_w, lienzo_h, (int)c);
    return self;
}
static mrb_value l_ancho(mrb_state *mrb, mrb_value self) { (void)mrb; (void)self; return INT(lienzo_w); }
static mrb_value l_alto(mrb_state *mrb, mrb_value self) { (void)mrb; (void)self; return INT(lienzo_h); }

void bos_wtk_init(mrb_state *mrb, const struct kapi *k)
{
    struct RClass *m, *v, *l;
    static const struct { const char *n; int c; } colores[] = {
        { "NEGRO", C_BLACK }, { "BLANCO", C_WHITE }, { "ROJO", C_RED }, { "CIAN", C_CYAN }, { "MORADO", C_PURPLE },
        { "VERDE", C_GREEN }, { "AZUL", C_BLUE }, { "AMARILLO", C_YELLOW }, { "NARANJA", C_ORANGE }, { "CAFE", C_BROWN },
        { "ROSA", C_LRED }, { "GRIS_OSCURO", C_DGREY }, { "GRIS", C_GREY }, { "VERDE_CLARO", C_LGREEN },
        { "AZUL_CLARO", C_LBLUE }, { "GRIS_CLARO", C_LGREY }, { "NINGUNO", -1 },
        { "CARA", C_T_CARA }, { "TEXTO", C_T_TEXTO }, { "PAPEL", C_T_PAPEL }, { "ACENTO", C_T_ACENTO },
    };
    int i;
    K = k;
    R = mrb;
    guardados = mrb_ary_new(mrb);
    mrb_gc_register(mrb, guardados);
    v_obj = mrb_nil_value();
    error_pendiente = mrb_nil_value();
    for (i = 0; i < WT_MAX; i++) bloques[i] = bloques_clic[i] = mrb_nil_value();
    for (i = 0; i < WT_MENUS; i++) bloques_menu[i] = mrb_nil_value();
    bloque_armar = bloque_tecla = bloque_cada = bloque_cerrar = bloque_tam = mrb_nil_value();
    cerrada = 1;

    m = mrb_define_module(mrb, "WTK");
    mrb_define_module_function(mrb, m, "ventana", w_ventana, MRB_ARGS_ARG(3, 1) | MRB_ARGS_BLOCK());
    for (i = 0; i < (int)(sizeof colores / sizeof colores[0]); i++)
        mrb_define_const(mrb, m, colores[i].n, mrb_fixnum_value(colores[i].c));

    v = mrb_define_class_under(mrb, m, "Ventana", mrb->object_class);
    mrb_define_method(mrb, v, "etiqueta", v_etiqueta, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, v, "boton", v_boton, MRB_ARGS_REQ(5) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "casilla", v_casilla, MRB_ARGS_ARG(3, 1) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "radio", v_radio, MRB_ARGS_REQ(5) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "caja", v_caja, MRB_ARGS_ARG(3, 2) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "lista", v_lista, MRB_ARGS_REQ(5) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "barra", v_barra, MRB_ARGS_ARG(4, 1));
    mrb_define_method(mrb, v, "deslizador", v_deslizador, MRB_ARGS_ARG(4, 2) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "marco", v_marco, MRB_ARGS_ARG(4, 1));
    mrb_define_method(mrb, v, "visor", v_visor, MRB_ARGS_ARG(4, 1));
    mrb_define_method(mrb, v, "lienzo", v_lienzo, MRB_ARGS_REQ(4) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "al_clic", v_al_clic, MRB_ARGS_REQ(1) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "menu", v_menu, MRB_ARGS_REQ(2) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "texto", v_texto, MRB_ARGS_ARG(1, 1));
    mrb_define_method(mrb, v, "valor", v_valor, MRB_ARGS_ARG(1, 1));
    mrb_define_method(mrb, v, "items", v_items, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, v, "mostrar", v_mostrar, MRB_ARGS_ARG(1, 1));
    mrb_define_method(mrb, v, "activo", v_activo, MRB_ARGS_ARG(1, 1));
    mrb_define_method(mrb, v, "color", v_color, MRB_ARGS_ARG(2, 1));
    mrb_define_method(mrb, v, "foco", v_foco, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "mover", v_mover, MRB_ARGS_REQ(5));
    mrb_define_method(mrb, v, "ancla", v_ancla, MRB_ARGS_REQ(1) | MRB_ARGS_REST());
    mrb_define_method(mrb, v, "redibujar", v_redibujar, MRB_ARGS_NONE());
    mrb_define_method(mrb, v, "aviso", v_aviso, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "titulo", v_titulo, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "fondo", v_fondo, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "cerrar", v_cerrar, MRB_ARGS_NONE());
    mrb_define_method(mrb, v, "tamano", v_tamano, MRB_ARGS_NONE());
    mrb_define_method(mrb, v, "al_tecla", v_al_tecla, MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "cada", v_cada, MRB_ARGS_REQ(1) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "al_cerrar", v_al_cerrar, MRB_ARGS_BLOCK());
    mrb_define_method(mrb, v, "al_cambiar_tamano", v_al_cambiar_tamano, MRB_ARGS_BLOCK());

    l = mrb_define_class_under(mrb, m, "Lienzo", mrb->object_class);
    mrb_define_class_method(mrb, l, "rect", l_rect, MRB_ARGS_REQ(5));
    mrb_define_class_method(mrb, l, "marco", l_marco, MRB_ARGS_REQ(5));
    mrb_define_class_method(mrb, l, "punto", l_punto, MRB_ARGS_REQ(3));
    mrb_define_class_method(mrb, l, "linea", l_linea, MRB_ARGS_REQ(5));
    mrb_define_class_method(mrb, l, "circulo", l_circulo, MRB_ARGS_ARG(4, 1));
    mrb_define_class_method(mrb, l, "texto", l_texto, MRB_ARGS_ARG(4, 1));
    mrb_define_class_method(mrb, l, "limpiar", l_limpiar, MRB_ARGS_OPT(1));
    mrb_define_class_method(mrb, l, "ancho", l_ancho, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, l, "alto", l_alto, MRB_ARGS_NONE());
}
