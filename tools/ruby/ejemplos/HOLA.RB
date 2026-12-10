# HOLA.RB - ejemplo de Ruby en BASIC-OS
#   RUNBIN "HD0.1:/APPS/MRUBY.BIN","HOLA.RB Carlos"
nombre = ARGV[0] || "mundo"
puts "Hola, #{nombre}, desde Ruby #{RUBY_VERSION} (mruby) en BASIC-OS #{BOS::VERSION}"
puts BOS.info

# el modulo BOS habla con el kernel
puts "Discos:"
BOS.drives.each { |d| puts "  #{d}" }

puts "Raiz del disco:"
(BOS.dir("HD0.1:/") || []).first(8).each do |nombre, bytes, carpeta|
  puts format("  %-14s %s", nombre, carpeta ? "<DIR>" : "#{bytes} bytes")
end

# y tambien con BASIC
BOS.basic "PRINT \"(esto lo imprimio BASIC: 6*7 =\"; 6*7; \")\""
puts "BASIC calcula 6*7+1 = #{BOS.eval("6*7+1")}"

# un poco de Ruby normal
primos = (2..50).select { |n| (2..Math.sqrt(n)).none? { |d| (n % d).zero? } }
puts "Primos hasta 50: #{primos.join(' ')}"
cuenta = %w[ruby basic ruby os ruby basic].tally
puts "Tally: #{cuenta.inspect}"
t = BOS.ms
BOS.sleep 250
puts "Dormi #{BOS.ms - t} ms"
