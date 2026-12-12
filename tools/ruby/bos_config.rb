# bos_config.rb - como se compila mruby para BASIC-OS (lo usa tools/ruby/build.sh)
#
# Dos compilaciones:
#   host  -> mrbc para tu Linux (lo usa mruby para meter su biblioteca en Ruby dentro de la libmruby.a)
#   bos   -> libmruby.a con musl-gcc y las banderas de los programas de la tienda (como MPLAY): sin PIC, sin
#            protector de pila. Corre encima de la capa Linux de MPLAY (tools/mplay/linux.c).
TOP = File.expand_path('../..', __dir__)

MRuby::Build.new do |conf|
  conf.toolchain :gcc
  conf.gem core: 'mruby-compiler'
  conf.gem core: 'mruby-bin-mrbc'
  conf.build_dir = File.join(__dir__, 'build', 'host')
end

MRuby::CrossBuild.new('bos') do |conf|
  conf.toolchain :gcc
  conf.build_dir = File.join(__dir__, 'build', 'bos')
  flags = %w(-O2 -fno-pic -fno-pie -fno-stack-protector -fcf-protection=none -fno-asynchronous-unwind-tables)
  conf.cc do |cc|
    cc.command = 'musl-gcc'
    cc.flags = flags
    cc.include_paths << TOP
  end
  conf.linker.command = 'musl-gcc'
  conf.archiver.command = 'ar'

  conf.gembox 'stdlib'                     # Array/Hash/String/Enumerable extendidos, Set, Fiber, Enumerator...
  conf.gembox 'stdlib-ext'                 # pack, sprintf, Time, Struct, Data, Random
  conf.gem core: 'mruby-math'
  conf.gem core: 'mruby-rational'
  conf.gem core: 'mruby-complex'
  conf.gem core: 'mruby-metaprog'
  conf.gem core: 'mruby-method'
  conf.gem core: 'mruby-eval'
  conf.gem core: 'mruby-compiler'          # para correr codigo fuente (.rb e IRB), no solo bytecode
  conf.gem core: 'mruby-print'
  conf.gem core: 'mruby-error'
  conf.gem File.join(__dir__, 'mruby-bos') # el modulo BOS: la kapi de BASIC-OS en Ruby

  conf.defines << 'MRB_UTF8_STRING'        # String#size por caracteres, no bytes
  conf.defines << 'MRB_USE_DEBUG_HOOK'     # ESC corta un programa colgado (main.c: esc_hook)
  conf.test_runner.command = 'true'        # las pruebas de mruby no corren aqui (corren dentro de BOS)
  conf.bins = []
end
