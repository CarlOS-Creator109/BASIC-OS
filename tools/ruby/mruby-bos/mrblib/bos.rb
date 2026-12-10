# bos.rb - lo que se arma en Ruby encima de las funciones en C de BOS (src/bos.c)
module BOS
  # pantalla y texto: van por el interprete de BASIC, asi se comportan igual que en BASIC
  def self.cls;                 basic("CLS"); end
  def self.locate(fila, col);   basic("LOCATE #{fila.to_i},#{col.to_i}"); end
  def self.color(tinta, fondo = nil)
    fondo ? basic("COLOR #{tinta.to_i},#{fondo.to_i}") : basic("COLOR #{tinta.to_i}")
  end
  def self.beep;                basic("BEEP"); end

  # BOS.run "PRINT 1+1" -> igual que basic, pero levanta un error si BASIC se queja
  def self.run(linea)
    basic(linea) or raise "BASIC no acepto: #{linea}"
  end

  # espera una tecla y la devuelve como texto ("a", "\n") o como simbolo (:up, :down, :left, :right...)
  KEYS = { KEY_UP => :up, KEY_DOWN => :down, KEY_LEFT => :left, KEY_RIGHT => :right,
           KEY_HOME => :home, KEY_END => :end, KEY_DEL => :del, 27 => :esc, 8 => :backspace, 13 => "\n" }
  def self.key
    k = getkey
    KEYS[k] || k.chr
  end

  # leer una linea del teclado, con eco (para programas que no usan gets)
  def self.input(prompt = "")
    print prompt
    s = ""
    loop do
      k = getkey
      case k
      when 13, 10 then print "\n"; return s
      when 8, 127 then (s = s[0...-1]; print "\b") unless s.empty?
      when 27 then print "\n"; return nil
      else
        k = k.chr.swapcase.ord if (65..90).include?(k) || (97..122).include?(k)   # como en IRB: sin Shift, minusculas
        if k >= 32 && k < 128
          s << k.chr
          print k.chr
        end
      end
    end
  end

  # archivos como en Ruby: BOS.file("HD0.1:/HOME/X.TXT") { |t| ... }
  def self.exist?(ruta);  !read(ruta).nil?; end
  def self.lines(ruta);   (read(ruta) || "").split("\n"); end
  def self.append(ruta, texto); write(ruta, texto, true); end

  def self.info
    w, h = screen
    pant = w > 0 ? "escritorio #{w}x#{h}" : "consola #{text_size.join('x')}"
    r = ram
    "BASIC-OS #{VERSION} (kapi #{KAPI}), #{pant}, RAM #{r[:total]} MB (#{r[:free]} MB libres en bancos)"
  end
end

# gets lee del teclado de BASIC-OS (no hay stdin): devuelve la linea con "\n", o nil si se pulsa ESC
module Kernel
  def gets(*)
    s = BOS.input
    s && (s + "\n")
  end
end

# exit / quit: terminan el programa (MRUBY) o la sesion (IRB) de forma ordenada
class BOSExit < Exception
  attr_reader :status
  def initialize(status = 0)
    @status = status
    super("exit")
  end
end
module Kernel
  def exit(status = 0)
    raise BOSExit.new(status == true ? 0 : (status == false ? 1 : status.to_i))
  end
  def quit(status = 0)
    exit(status)
  end
end
