# wtk.rb - nombres en ingles y ayudas para el modulo WTK (src/wtk.c)
module WTK
  def self.window(titulo, ancho, alto, redimensionable = false, &b)
    ventana(titulo, ancho, alto, redimensionable, &b)
  end

  class Ventana
    alias label etiqueta
    alias button boton
    alias check casilla
    alias input caja
    alias list lista
    alias progress barra
    alias slider deslizador
    alias box marco
    alias textview visor
    alias canvas lienzo
    alias on_click al_clic
    alias text texto
    alias value valor
    alias show mostrar
    alias enable activo
    alias focus foco
    alias move mover
    alias anchor ancla
    alias redraw redibujar
    alias message aviso
    alias title titulo
    alias background fondo
    alias close cerrar
    alias size tamano
    alias on_key al_tecla
    alias every cada
    alias on_close al_cerrar
    alias on_resize al_cambiar_tamano

    # ocultar = mostrar(id, false); desactivar = activo(id, false)
    def ocultar(id);    mostrar(id, false); end
    def desactivar(id); activo(id, false);  end
    alias hide ocultar
    alias disable desactivar
  end

  class Lienzo
    class << self
      alias fill_rect rect
      alias frame marco
      alias pixel punto
      alias line linea
      alias circle circulo
      alias text texto
      alias clear limpiar
      alias width ancho
      alias height alto
    end
  end

  # colores en ingles
  BLACK = NEGRO; WHITE = BLANCO; RED = ROJO; CYAN = CIAN; PURPLE = MORADO; GREEN = VERDE; BLUE = AZUL
  YELLOW = AMARILLO; ORANGE = NARANJA; BROWN = CAFE; PINK = ROSA; DARK_GREY = GRIS_OSCURO; GREY = GRIS
  LIGHT_GREEN = VERDE_CLARO; LIGHT_BLUE = AZUL_CLARO; LIGHT_GREY = GRIS_CLARO; NONE = NINGUNO
  FACE = CARA; TEXT = TEXTO; PAPER = PAPEL; ACCENT = ACENTO
end
