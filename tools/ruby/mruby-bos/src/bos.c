/* bos.c - el modulo BOS de mruby: la kapi de BASIC-OS vista desde Ruby
 *
 *   BOS.print "hola\n"              BOS.basic "CLS"  (cualquier sentencia de BASIC)   BOS.eval "2+3"  -> 5
 *   BOS.ms   BOS.sleep 500          BOS.poll -> tecla o nil   BOS.getkey -> espera una   BOS.esc? -> true/false
 *   BOS.read "HD0.1:/HOME/X.TXT"    BOS.write ruta, texto  (append: true para anadir)
 *   BOS.dir "HD0.1:/"  -> [[nombre, bytes, carpeta?], ...]   BOS.mkdir / BOS.remove / BOS.rename
 *   BOS.screen -> [ancho, alto]   BOS.text_size -> [columnas, filas]   BOS.mouse -> [x, y, botones]
 *   BOS.ram -> {total:, free:} en MB   BOS.drives -> ["HD0 ...", ...]   BOS.exec "PONG.APP"
 *   BOS.sound tipo, hz, arg, ms   BOS.args   BOS::VERSION   BOS::KAPI   BOS::KEY_UP ...
 * Lo que se arma encima en Ruby (cls, locate, color, beep, puts con color...) esta en mrblib/bos.rb.
 *
 * Cada llamada al kernel puede pasar por la BIOS y tocar FS y CR0: despues se llama a bos_after_kernel()
 * para dejarlos como los quiere musl (ver tools/mplay/linux.c). Por eso todo va por la macro KC().
 */
#include <string.h>
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/hash.h>
#include <mruby/string.h>
#include <mruby/variable.h>
#include "kapi.h"
#include "version.h"

extern const struct kapi *K;
void bos_after_kernel(void);
#define KC(x) do { x; bos_after_kernel(); } while (0)

static mrb_value b_print(mrb_state *mrb, mrb_value self)
{
    char *s;
    (void)self;
    mrb_get_args(mrb, "z", &s);
    KC(K->print(s));
    return mrb_nil_value();
}

static mrb_value b_basic(mrb_state *mrb, mrb_value self)
{
    char *s;
    int r;
    (void)self;
    mrb_get_args(mrb, "z", &s);
    KC(r = K->basic_do(s));
    return mrb_bool_value(r == 0);
}

static mrb_value b_eval(mrb_state *mrb, mrb_value self)
{
    char *s;
    int r, v = 0;
    (void)self;
    mrb_get_args(mrb, "z", &s);
    KC(r = K->basic_eval(s, &v));
    return r == 0 ? mrb_fixnum_value(v) : mrb_nil_value();
}

static mrb_value b_ms(mrb_state *mrb, mrb_value self)
{
    unsigned v;
    (void)self;
    KC(v = K->ms());
    return mrb_int_value(mrb, (mrb_int)v);
}

static mrb_value b_sleep(mrb_state *mrb, mrb_value self)
{
    mrb_int ms;
    (void)self;
    mrb_get_args(mrb, "i", &ms);
    if (ms > 0) KC(K->sleep((int)ms));
    return mrb_nil_value();
}

static mrb_value b_poll(mrb_state *mrb, mrb_value self)
{
    int k;
    (void)mrb; (void)self;
    KC(k = K->poll());
    return k ? mrb_fixnum_value(k) : mrb_nil_value();
}

static mrb_value b_getkey(mrb_state *mrb, mrb_value self)
{
    int k;
    (void)mrb; (void)self;
    for (;;) {
        KC(k = K->poll());
        if (k) return mrb_fixnum_value(k);
        KC(K->sleep(10));
    }
}

static mrb_value b_esc(mrb_state *mrb, mrb_value self)
{
    int e;
    (void)mrb; (void)self;
    KC(e = K->esc());
    return mrb_bool_value(e != 0);
}

static mrb_value b_sound(mrb_state *mrb, mrb_value self)
{
    mrb_int kind, hz, arg, ms;
    (void)self;
    mrb_get_args(mrb, "iiii", &kind, &hz, &arg, &ms);
    KC(K->sound((int)kind, (int)hz, (int)arg, (int)ms));
    return mrb_nil_value();
}

/* ---- archivos ---- */
static mrb_value b_read(mrb_state *mrb, mrb_value self)
{
    char *spec, buf[4096];
    int fd, n;
    mrb_value out;
    (void)self;
    mrb_get_args(mrb, "z", &spec);
    KC(fd = K->f_open(spec, O_RD));
    if (fd < 0)
        return mrb_nil_value();
    out = mrb_str_new(mrb, 0, 0);
    for (;;) {
        KC(n = K->f_read(fd, buf, sizeof buf));
        if (n <= 0) break;
        mrb_str_cat(mrb, out, buf, (size_t)n);
    }
    KC(K->f_close(fd));
    return out;
}

static mrb_value b_write(mrb_state *mrb, mrb_value self)
{
    char *spec, *data;
    mrb_int len;
    mrb_bool app = FALSE;
    int fd, n, done = 0;
    (void)self;
    mrb_get_args(mrb, "zs|b", &spec, &data, &len, &app);
    KC(fd = K->f_open(spec, app ? (O_WR | O_APP) : (O_WR | O_NEW)));
    if (fd < 0 && app)
        KC(fd = K->f_open(spec, O_WR | O_NEW));
    if (fd < 0)
        return mrb_nil_value();
    while (done < len) {
        KC(n = K->f_write(fd, data + done, (int)(len - done)));
        if (n <= 0) break;
        done += n;
    }
    KC(n = K->f_close(fd));
    if (n < 0)
        return mrb_nil_value();
    return mrb_fixnum_value(done);
}

static mrb_state *dir_mrb;
static mrb_value dir_ary;
static void dir_cb(const char *name, unsigned int size, int isdir)
{
    mrb_value e[3];
    bos_after_kernel();
    e[0] = mrb_str_new_cstr(dir_mrb, name);
    e[1] = mrb_int_value(dir_mrb, (mrb_int)size);
    e[2] = mrb_bool_value(isdir != 0);
    mrb_ary_push(dir_mrb, dir_ary, mrb_ary_new_from_values(dir_mrb, 3, e));
}

static mrb_value b_dir(mrb_state *mrb, mrb_value self)
{
    char *spec;
    int r;
    (void)self;
    mrb_get_args(mrb, "z", &spec);
    dir_mrb = mrb;
    dir_ary = mrb_ary_new(mrb);
    KC(r = K->dir(spec, dir_cb));
    if (r < 0)
        return mrb_nil_value();
    return dir_ary;
}

static mrb_value fsop1(mrb_state *mrb, int op)
{
    char *a, *b = 0;
    int r;
    mrb_get_args(mrb, op == FSOP_RENAME ? "zz" : "z", &a, &b);
    KC(r = K->fsop(op, a, 0, 0, b));
    return mrb_bool_value(r == 0);
}
static mrb_value b_mkdir(mrb_state *mrb, mrb_value self)  { (void)self; return fsop1(mrb, FSOP_MKDIR); }
static mrb_value b_remove(mrb_state *mrb, mrb_value self) { (void)self; return fsop1(mrb, FSOP_REMOVE); }
static mrb_value b_rename(mrb_state *mrb, mrb_value self) { (void)self; return fsop1(mrb, FSOP_RENAME); }

/* ---- la maquina ---- */
static mrb_value b_screen(mrb_state *mrb, mrb_value self)
{
    mrb_value e[2];
    int w, h;
    (void)self;
    KC(w = K->scr_w());
    KC(h = K->scr_h());
    e[0] = mrb_fixnum_value(w);
    e[1] = mrb_fixnum_value(h);
    return mrb_ary_new_from_values(mrb, 2, e);
}

static mrb_value b_text_size(mrb_state *mrb, mrb_value self)
{
    mrb_value e[2];
    int c = 80, r = 25;
    (void)self;
    if (K->ver >= 12 && K->con_size) KC(K->con_size(&c, &r));
    e[0] = mrb_fixnum_value(c);
    e[1] = mrb_fixnum_value(r);
    return mrb_ary_new_from_values(mrb, 2, e);
}

static mrb_value b_mouse(mrb_state *mrb, mrb_value self)
{
    mrb_value e[3];
    int x = 0, y = 0, b = 0;
    (void)self;
    KC(K->mouse(&x, &y, &b));
    e[0] = mrb_fixnum_value(x);
    e[1] = mrb_fixnum_value(y);
    e[2] = mrb_fixnum_value(b);
    return mrb_ary_new_from_values(mrb, 3, e);
}

static mrb_value b_ram(mrb_state *mrb, mrb_value self)
{
    mrb_value h = mrb_hash_new(mrb);
    unsigned long long tot = 0, fr = 0, bank = 0, top = 0;
    (void)self;
    if (K->ver >= 7 && K->ram) {
        KC(tot = K->ram(RAM_INFO, 0, 0, 0));
        KC(fr = K->ram(RAM_INFO, 0, 1, 0));
        KC(bank = K->ram(RAM_INFO, 0, 2, 0));
        KC(top = K->ram(RAM_INFO, 0, 3, 0));
    }
    mrb_hash_set(mrb, h, mrb_symbol_value(mrb_intern_lit(mrb, "total")), mrb_int_value(mrb, (mrb_int)(top >> 20)));
    mrb_hash_set(mrb, h, mrb_symbol_value(mrb_intern_lit(mrb, "free")), mrb_int_value(mrb, (mrb_int)((fr * bank) >> 20)));
    mrb_hash_set(mrb, h, mrb_symbol_value(mrb_intern_lit(mrb, "banks")), mrb_int_value(mrb, (mrb_int)tot));
    return h;
}

static mrb_value b_drives(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_ary_new(mrb);
    char line[96];
    int i, r;
    (void)self;
    for (i = 0; i < 32; i++) {
        line[0] = 0;
        KC(r = K->drive_line(i, line));
        if (r <= 0) break;
        mrb_ary_push(mrb, a, mrb_str_new_cstr(mrb, line));
    }
    return a;
}

static mrb_value b_exec(mrb_state *mrb, mrb_value self)
{
    char *s;
    int r;
    (void)self;
    mrb_get_args(mrb, "z", &s);
    KC(r = K->exec(s));
    return mrb_fixnum_value(r);
}

static mrb_value b_args(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_str_new_cstr(mrb, K->args ? K->args : "");
}

void bos_wtk_init(mrb_state *mrb, const struct kapi *k);   /* wtk.c: el modulo WTK (ventanas) */
void mrb_mruby_bos_gem_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "BOS");
    mrb_define_module_function(mrb, m, "print",  b_print,  MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "basic",  b_basic,  MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "eval",   b_eval,   MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "ms",     b_ms,     MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "sleep",  b_sleep,  MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "poll",   b_poll,   MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "getkey", b_getkey, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "esc?",   b_esc,    MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "sound",  b_sound,  MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, m, "read",   b_read,   MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "write",  b_write,  MRB_ARGS_ARG(2, 1));
    mrb_define_module_function(mrb, m, "dir",    b_dir,    MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "mkdir",  b_mkdir,  MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "remove", b_remove, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "rename", b_rename, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, m, "screen", b_screen, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "text_size", b_text_size, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "mouse",  b_mouse,  MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "ram",    b_ram,    MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "drives", b_drives, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "exec",   b_exec,   MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "args",   b_args,   MRB_ARGS_NONE());
    mrb_define_const(mrb, m, "VERSION", mrb_str_new_cstr(mrb, PCB_VERSION));
    bos_wtk_init(mrb, K);
    mrb_define_const(mrb, m, "KAPI", mrb_fixnum_value((mrb_int)K->ver));
    mrb_define_const(mrb, m, "KEY_UP", mrb_fixnum_value(KEY_UP));
    mrb_define_const(mrb, m, "KEY_DOWN", mrb_fixnum_value(KEY_DOWN));
    mrb_define_const(mrb, m, "KEY_LEFT", mrb_fixnum_value(KEY_LEFT));
    mrb_define_const(mrb, m, "KEY_RIGHT", mrb_fixnum_value(KEY_RIGHT));
    mrb_define_const(mrb, m, "KEY_HOME", mrb_fixnum_value(KEY_HOME));
    mrb_define_const(mrb, m, "KEY_END", mrb_fixnum_value(KEY_END));
    mrb_define_const(mrb, m, "KEY_DEL", mrb_fixnum_value(KEY_DEL));
}

void mrb_mruby_bos_gem_final(mrb_state *mrb)
{
    (void)mrb;
}
