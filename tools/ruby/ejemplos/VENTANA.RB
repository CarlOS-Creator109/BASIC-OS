# VENTANA.RB - una ventana de WTK desde Ruby (0007). Correla en una TERMINAL del escritorio:
#   RUBY "HD0.1:/HOME/BOS/VENTANA.RB"
# La ventana se queda abierta hasta que la cierras (X, Esc o el boton SALIR); despues el programa sigue.
clics = 0
puntos = []

WTK.ventana("RUBY + WTK", 460, 350) do |v|
  v.menu("ARCHIVO", ["LIMPIAR DIBUJO", "SALIR"]) do |i|
    if i == 0
      puntos.clear
      v.redibujar
    else
      v.cerrar
    end
  end

  saludo = v.etiqueta(10, 30, "HOLA DESDE RUBY")
  hora   = v.etiqueta(300, 30, "")
  v.boton(10, 56, 140, 26, "CUENTA") do
    clics += 1
    v.texto(saludo, "CLICS: #{clics}")
  end
  v.casilla(160, 60, "EN MAYUSCULAS", true) do |si|
    v.texto(saludo, si ? "HOLA DESDE RUBY" : "hola desde ruby")
  end

  nombre = v.caja(10, 96, 200, "ESCRIBE Y ENTER") { |t| v.aviso("ESCRIBISTE: #{t}") }

  v.lista(10, 128, 200, 100, %w(MANZANA PERA UVA MANGO SANDIA)) do |i, como|
    v.texto(saludo, "FRUTA #{i}") if como == :cambio
    v.aviso("ABRISTE LA FRUTA #{i}") if como == :abrir
  end

  barra = v.barra(10, 240, 200, 18, 100)
  v.deslizador(10, 266, 200, 20, 100, 30) { |n| v.valor(barra, n) }
  v.valor(barra, 30)

  dibujo = v.lienzo(222, 56, 226, 230) do |d|
    d.limpiar WTK::NEGRO
    d.marco 0, 0, d.ancho, d.alto, WTK::GRIS
    d.texto 8, 8, "CLIC PARA DIBUJAR", WTK::VERDE_CLARO
    puntos.each_with_index { |(x, y), k| d.circulo x, y, 6, 2 + k % 14, true }
    d.linea 0, d.alto - 1, d.ancho - 1, 0, WTK::AZUL_CLARO
  end
  v.al_clic(dibujo) do |x, y, botones|
    if botones & 1 == 1
      puntos << [x, y]
      v.redibujar
    end
  end

  v.boton(360, 294, 88, 26, "SALIR") { v.cerrar }

  v.cada(1000) { v.texto(hora, "SEG: #{BOS.ms / 1000}") }
  v.al_cerrar { puts "LA VENTANA SE CERRO: #{clics} CLICS, #{puntos.size} PUNTOS" }
end

puts "FIN DEL PROGRAMA"
