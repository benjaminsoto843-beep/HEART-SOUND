# HEART SOUND 0.3.48 — perfiles automáticos y biblioteca musical

## Novedades de 0.3.48 — recuperación automática del perfil
- La aplicación Windows busca el perfil predeterminado en `%APPDATA%\HEART SOUND\default.hsp` al iniciar.
- Al cerrar, guarda de forma automática el perfil activo en esa ubicación, creando la carpeta si hace falta.
- El guardado automático usa el mismo formato validado y escritura temporal segura del sistema de perfiles.
- Se mantienen los botones para guardar y cargar perfiles `.hsp` con nombres y ubicaciones elegidos por el usuario.
- Si no existe un perfil predeterminado o falla la lectura/escritura, HEART SOUND continúa con su perfil inicial y no bloquea el cierre.

**Validación:** núcleo compilado en Linux y 12/12 pruebas portables superadas. La ventana Win32 y WASAPI todavía necesitan compilación y prueba en Windows real.

## Novedades de 0.3.47 — perfiles conectados a la ventana Windows
- La ventana incorpora **Guardar perfil** y **Cargar perfil** para archivos `.hsp`.
- El perfil cargado se usa al iniciar, actualizar y cambiar de pista durante la sesión.
- Se informa si el perfil activo es HEART Live u Original Directo.
- El guardado solicita confirmación antes de sobrescribir; la carga exige un archivo existente.
- Los archivos de audio originales no se modifican.

**Límite:** los valores de EQ se conservan dentro del perfil, pero aún no hay controles visuales de bandas ni aplicación individual de EQ en la ventana. La interfaz Win32/WASAPI requiere compilación y prueba en Windows real.

## Novedades de 0.3.46 — perfiles de audio persistentes
- Añade `AudioProfile`, un formato versionado (`.hsp`) para guardar y recuperar el nombre del perfil, frecuencia de muestreo, preamplificación, techo de salida, liberación y anticipación del limitador, modo directo, estado del limitador y las diez bandas EQ.
- Incluye validación de rangos y valores finitos antes de guardar o aplicar un perfil; la carga rechaza campos ausentes, duplicados, desconocidos y versiones no compatibles.
- La escritura se realiza primero a un archivo temporal y después reemplaza el destino; en Windows utiliza reemplazo con `MoveFileExW`.
- `AudioProfile::apply()` configura el motor y restaura las diez bandas. Debe llamarse desde el hilo de control con el flujo detenido, nunca desde el callback de audio.
- El perfil nuevo `HEART Live` inicia con DSP activo y EQ plana. El modo `Original Directo` se conserva como opción mediante `Settings::directMode`.
- Se añade una prueba de ida y vuelta, aplicación al motor y protección ante archivos corruptos.

**Límite de esta entrega:** el guardado/cargado ya está implementado y probado en el núcleo, pero todavía no está conectado a botones de la ventana Windows. La interfaz y la ruta WASAPI deben compilarse y probarse en Windows real antes de dar por terminada la integración en el HP Victus.

## Novedades de 0.3.45
- Incorpora importación y exportación de listas M3U8 (UTF-8), con rutas relativas para que la lista pueda moverse junto a la biblioteca.
- La importación reconoce comentarios `#EXTM3U` y `#EXTINF`, resuelve rutas relativas desde la carpeta de la lista y agrega a la biblioteca los archivos válidos que aún no estaban indexados.
- Conserva el orden y las repeticiones de pistas de la lista; informa cuántas pistas cargó y cuántas rutas faltaban o se omitieron.
- Añade `MusicLibrary::addFile()` para incorporar archivos individuales sin volver a escanear toda una carpeta; mantiene la detección real de formatos y la comprobación del decodificador.
- El guardado valida la carpeta de destino y comprueba errores de escritura; la carga valida archivos y respeta el límite de capacidad de la cola.

## Novedades de 0.3.44
- Añade barra de progreso y tiempo actual/duración en la ventana nativa de Windows.
- La búsqueda temporal desde la interfaz solo se habilita al pausar; el movimiento del control no es sobrescrito por el temporizador visual.
- La GUI utiliza la búsqueda coordinada del controlador, evitando reposicionar el decodificador mientras el audio está activo.

## Novedades de 0.3.43
- El pipeline contabiliza los frames de salida realmente entregados por el conversor de frecuencia, sin confundirlos con audio precargado.
- La sesión expone posición y duración en segundos; el tiempo no avanza mientras está pausada.
- El controlador incorpora `seekToSeconds()`: solo acepta búsquedas en pausa, detiene y une los hilos de salida/decodificación, reposiciona el decodificador y reconstruye la reproducción manteniendo la pausa.
- Se valida el rango de búsqueda y se informa un error claro si la canción no tiene metadatos utilizables.
- Se ampliaron las pruebas MP3/FLAC para verificar frames reproducidos, rechazo de búsqueda durante reproducción y posición correcta tras buscar.

## Novedades de 0.3.42
- Añade controles **Anterior** y **Siguiente** a la ventana nativa de Windows.
- Conecta esos controles con `PlaylistPlaybackController::previous()` y `next()`.
- Actualiza la selección visible, el nombre, el formato y la ruta cuando se navega manualmente.
- Sincroniza la fila seleccionada cuando el avance automático cambia de canción.
- Mantiene la reproducción, pausa y detención de 0.3.40; los archivos originales no se modifican.
- Corrige el texto de estado de la lista para que no anuncie siempre que la reproducción está pendiente.

## Validación y límites
- La compilación y las pruebas portables del núcleo se ejecutan en este entorno Linux.
- La ventana Win32 y la salida WASAPI requieren compilación y prueba en Windows; no se declara validación en el HP Victus hasta realizarla allí.
- La barra y búsqueda temporal de la interfaz Win32 están implementadas en el código, pero requieren compilación y prueba en Windows real antes de considerarse validadas de extremo a extremo.
- La compatibilidad MP3/FLAC/OGG depende de la disponibilidad de una compilación adecuada de libsndfile.

## Compilar y probar
```bash
cmake -S . -B build -DHEART_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

En Windows, abrir el proyecto con Visual Studio/CMake o ejecutar los mismos comandos desde Developer PowerShell. El ejecutable gráfico se llama `heart_player_gui.exe`.

---

# Historial
- **0.3.40:** conexión inicial de la ventana con el controlador de reproducción WASAPI; reproducir, pausar, reanudar, detener y avance automático.
- **0.3.39:** orden personalizado de la lista.
- **0.3.38:** selección y administración de canciones.
- **0.3.37:** lista de canciones y arrastrar desde el Explorador.
- **0.3.36 y anteriores:** base de motor, decodificación, DSP, biblioteca y pruebas; consultar los paquetes históricos para el detalle de cada etapa.


## 0.3.42 — Controles de lista integrados
- La interfaz Windows incorpora controles funcionales de reproducción aleatoria y repetición.
- Aleatorio conserva la pista que ya estaba seleccionada al cambiar de modo.
- Repetición permite alternar entre desactivada, repetir lista y repetir canción.
- Al reordenar o quitar pistas, los modos activos se restauran en la nueva cola.
- Se corrigió el mensaje de formatos: ya no anuncia WMA como admitido, porque no está implementado en el selector ni en el detector.
- Se ampliaron las pruebas de integración para verificar conservación de pista, aleatorio y repetición de una canción.

**Limitación conocida:** la interfaz todavía solicita 48 kHz explícitamente y no incluye barra de progreso/búsqueda temporal; quedan planificados para una siguiente integración que incluya consulta segura de posición y seek coordinado con WASAPI.


## 0.3.43 — API de progreso y búsqueda
La posición reportada se basa en frames producidos por la ruta de salida a frecuencia del dispositivo. No se estima usando los frames decodificados por adelantado, por lo que el buffer no hace que el reloj visual se adelante. `seekToSeconds()` requiere pausa para evitar tocar el decodificador mientras el hilo de audio está activo. La GUI aún no muestra el control deslizante; esta entrega deja probada la base del motor para conectarlo después.


Interfaz Windows (0.3.44):
- Añade una barra de progreso con tiempo actual y duración total.
- La barra solo se habilita con la canción pausada; al soltar el control, busca la posición solicitada mediante el controlador, que detiene y vuelve a iniciar de forma coordinada los hilos de audio.
- La posición visual se actualiza desde el estado real del motor y no mientras el usuario arrastra el control.
- Requiere los controles comunes de Windows (Comctl32).


## 0.3.45 — Listas M3U8
- `PlaylistFile::saveM3U8()` exporta la cola actual en formato M3U8 UTF-8 con rutas relativas.
- `PlaylistFile::loadM3U8()` importa una lista, agrega a la biblioteca los archivos existentes que falten y reconstruye la cola respetando el orden.
- Las entradas repetidas se conservan como repeticiones intencionales; las rutas inexistentes y los formatos no admitidos se contabilizan por separado.
- `MusicLibrary::addFile()` permite incorporar un único archivo desde otros flujos de importación.
- Nueva prueba de ida y vuelta que exporta e importa una lista con subcarpetas y espacios en nombres.
