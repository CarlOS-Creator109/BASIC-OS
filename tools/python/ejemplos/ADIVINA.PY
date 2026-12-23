# ADIVINA.PY - adivina el numero (usa input). En BASIC:  PYTHON "ADIVINA.PY"
import random, time
random.seed(time.ticks_ms())
n = random.randint(1, 100)
print("Pense un numero del 1 al 100.")
intentos = 0
while True:
    try:
        x = int(input("Tu numero: "))
    except ValueError:
        print("Escribe un numero.")
        continue
    intentos += 1
    if x < n:
        print("Mas grande.")
    elif x > n:
        print("Mas chico.")
    else:
        print("Le atinaste en", intentos, "intentos!")
        break
