# Tarea 3 - Sistemas Operativos

Simulador en C++17 de asignación de archivos en almacenamiento secundario. Implementa los tres mecanismos vistos en clase: asignación **contigua**, **enlazada** e **indexada**.

**Integrante:** _Yeny Diaz_
**Video de demostración:** https://youtu.be/VJTTpN6uax8

## Cómo compilar y ejecutar

Se probó en Ubuntu(WSL). Hace falta `g++` con soporte para C++17.

```bash
g++ -Wall -Wextra -std=c++17 -lpthread main.cpp -o simulador
./simulador
```

Compila sin warnings con esos flags.

## Qué pide el programa

Al partir pregunta, en este orden:

1. Tamaño del disco en MB.
2. Tamaño de cada bloque en KB.
3. Mecanismo: `1` contigua, `2` enlazada, `3` indexada (también se puede escribir el nombre).
4. Tamaño mínimo de archivo en KB.
5. Tamaño máximo de archivo en KB.

Todos los valores tienen que ser enteros positivos; si se ingresa texto, un número negativo, cero o algo como `10abc`, avisa y vuelve a preguntar. Además:

- El bloque no puede ser más grande que el disco.
- El máximo de archivo tiene que ser mayor o igual al mínimo, y ninguno puede pasar del tamaño del disco.
- Para no pasarse de memoria, el disco no puede tener más de 10 millones de bloques.
- Si la entrada se cierra (por ejemplo con Ctrl+D), el programa sale en vez de quedarse pidiendo datos.

## Cómo funciona

El disco es un arreglo de bloques. Cada bloque guarda a qué archivo pertenece (`-1` si está libre), el puntero al siguiente bloque y, si es un bloque índice, la lista de bloques de datos a los que apunta. Aparte hay una lista de archivos donde cada uno tiene su id, su tamaño, su bloque de inicio y los bloques que usa (de datos y de índice), así siempre se sabe dónde está cada archivo.

Los archivos no se crean de verdad, solo se simula su tamaño y los bloques que ocupan.

Corren tres hilos que comparten el disco protegido con un mutex:

- **Creación:** cada 2 segundos crea un archivo con tamaño aleatorio dentro del rango dado.
- **Eliminación:** desde los 30 segundos, cada 5 segundos borra un archivo al azar y libera sus bloques.
- **Acceso:** desde los 30 segundos, cada 5 segundos elige un archivo al azar y una posición (byte) al azar dentro de él, busca el bloque que la contiene y muestra el bloque físico, cuántos accesos costó encontrarlo y la fragmentación externa en ese momento.

### Contigua

Busca el primer hueco libre donde quepan todos los bloques del archivo (first-fit). El archivo ocupa `ceil(tamaño / bloque)` bloques seguidos. El acceso cuesta siempre 1, porque el bloque físico se calcula como `inicio + bloque lógico`.

Acá sí existe fragmentación externa: puede haber bloques libres suficientes pero repartidos en huecos chicos. Se calcula como `bloques libres - hueco libre más grande`. Si el archivo nuevo no cabe en ningún hueco, la simulación termina.

El valor se calcula y se muestra en cada creación, eliminación y acceso, y además el programa va guardando el máximo y el promedio de todas esas mediciones para mostrarlos al final.

### Enlazada

Cada bloque reserva 4 bytes para el puntero al siguiente, entonces en cada uno caben `bloque - 4` bytes de datos. El archivo usa `ceil(tamaño / (bloque - 4))` bloques, que se toman de donde haya espacio libre (pueden quedar dispersos). Para llegar al bloque lógico `k` hay que recorrer la lista desde el inicio, así que cuesta `k + 1` accesos.

Como cualquier bloque libre sirve, no hay fragmentación externa (el programa muestra 0).

### Indexada

El archivo tiene bloques de datos y al menos un bloque índice. En un bloque índice caben `bloque / 4` punteros (suponiendo punteros de 4 bytes). Si el archivo tiene más bloques de datos que eso, se usan varios bloques índice encadenados, y cada uno gasta un puntero para apuntar al siguiente índice. Los bloques índice cuentan como espacio usado.

Para acceder se recorre la cadena de bloques índice hasta el que contiene el puntero buscado (1 acceso por índice) y después se lee el bloque de datos (+1). Un archivo chico cuesta 2 accesos; uno grande con varios índices cuesta más.

Igual que en la enlazada, no hay fragmentación externa.

## Cuándo termina

La simulación se detiene cuando un archivo nuevo no se puede guardar:

- no quedan bloques libres suficientes, o
- (solo contigua) hay bloques libres pero no existe un hueco contiguo del tamaño necesario.

Al terminar imprime el motivo y estas estadísticas: utilización del disco, archivos creados, eliminados y activos, fragmentación externa (final, máxima y promedio) y promedio de accesos por operación de acceso.

## Ejemplo de salida

Corrida con asignación enlazada, disco de 2 MB, bloques de 4 KB y archivos de 20 a 100 KB (se muestran solo algunas líneas):

```
[CREAR] Archivo #1 (33 KB) -> 9 bloques asignados (Inicio: #0). Libres: 503/512 | Frag. externa: 0 bloques.
[ELIMINAR] Archivo #3 eliminado (13 bloques liberados). Libres: 281/512 | Frag. externa: 0 bloques.
[ACCESO] Archivo #7 | Posicion logica: byte 87455 (bloque logico 21) -> Bloque fisico: #111 | Accesos requeridos: 22 | Frag. externa: 0 bloques.

=============================================
          SIMULACION FINALIZADA
=============================================
Motivo de termino: Espacio insuficiente en disco para asignacion enlazada (requeridos: 20 bloques, libres: 6).

Utilizacion del disco: 506 / 512 bloques (98.83%)
Archivos creados:      48
Archivos eliminados:   14
Archivos activos:      34
Fragmentacion externa: 0 bloques (0 KB | 0.00% del disco)
Frag. externa maxima:  0 bloques
Frag. externa promedio: 0.00 bloques
Accesos realizados:    14
Promedio de accesos:   6.71 accesos/operacion
=============================================
```

## Decisiones de diseño

- **Punteros de 4 bytes** en enlazada e indexada. Es una suposición de diseño, el enunciado no fija el tamaño.
- **Índices encadenados** en la indexada en vez de índices de varios niveles, porque es más simple de seguir y de contar los accesos.
- **Primer ajuste (first-fit)** en la contigua. Es simple y deja ver bien la fragmentación.
- Los ids de archivo no se reutilizan, aunque se borre el archivo.
- Los tamaños de archivo son enteros en KB y el bloque mínimo es de 1 KB.
- Si en un momento no hay archivos, los eventos de eliminar o acceder simplemente no hacen nada ese turno.
- Los tamaños de disco y bloque tienen un tope (1 TB de disco, 1 GB de bloque, 10 millones de bloques) para evitar desbordes de enteros y que el simulador se coma toda la memoria.

## Sugerencia para probarlo rápido

Con discos grandes la simulación puede tardar varios minutos en llenarse. Estos valores terminan en un par de minutos:

| Mecanismo | Disco | Bloque | Archivos |
|---|---|---|---|
| Contigua o enlazada | 1 MB | 1 KB | 20 a 70 KB |
| Indexada (se ven varios bloques índice) | 8 MB | 1 KB | 300 a 400 KB |