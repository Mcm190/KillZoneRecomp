> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall: la **versión de EE. UU. 01.81 (CUSA00190)** es la que uso para probar. Puedes probar con otras regiones, pero yo no puedo probarlas (mira *Se busca ayuda*).
>
> OWL es software libre bajo la **GNU GPL v2 o posterior**, igual que el port de Lesca sobre el que está hecho. Todos los créditos originales se mantienen.

## OWL 1.4

**In English:** [release notes 1.4.0](https://github.com/buser2/killzone-shadowfall-owl/blob/main/docs/release-notes/OWL-1.4.0.md)

Hola, soy Buser. Desde la 1.3 he trabajado en los problemas que me reportaron y he hecho mucho trabajo por dentro para mejorar cómo se juega, cómo se siente y cómo rinde el juego. Mi objetivo es terminar 2026 con un gran juego para todos. Y la gran novedad: OWL ahora también funciona de forma nativa en Linux, con un perfil para la Steam Deck (experimental).

La 1.3.0 salió el 22 de diciembre. La 1.4 llega 346 commits después. En resumen: menos pausas la primera vez que giras la cámara, un juego que comparte el procesador cuando tu PC está ocupado, un HDR que ya no se apaga con la generación de fotogramas, un launcher en el que es más fácil orientarse, y dos sitios nuevos donde jugar: una versión nativa para Linux y un perfil para Steam Deck.

Tres promesas antes de la lista:
- **Cada número de abajo viene de una prueba real**, y dice dónde se hizo y cuántas veces:
  - **Medido (mi PC)**: GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB de RAM, Windows 11.
  - **Medido (PC con Linux)**: Bazzite, Radeon RX 9070 XT (Mesa 26.3), Ryzen 7 5800X3D, un televisor 4K.
  - **Medido (Deck LCD)**: una Steam Deck LCD, manejada por red. Nadie la tuvo en las manos.
  - **Simulado**: mi PC frenado a propósito para que se comporte como uno más pequeño. Eso demuestra que el código hace lo correcto. **No** demuestra cómo se comporta una tarjeta pequeña de verdad.
  - **Sin probar**: nadie lo ha probado todavía.
- **Una máquina de cada tipo sigue siendo una sola máquina.** Nada de esto se ha ejecutado en una tarjeta gráfica AMD o Intel con Windows, en una tarjeta gráfica real de 8 GB o 16 GB, en un PC con 16 GB de RAM, en una tarjeta NVIDIA o Intel con Linux, ni en una Steam Deck OLED. La lista completa está abajo, en *Sin probar*.
- **Cuando falta un número, lo digo** en lugar de adivinarlo.

---

## 📊 Mejoras medidas

"Antes" es la versión justo anterior a cada arreglo, que no siempre es la 1.3.0. "1 ejecución de cada" significa una ejecución antes y una después.

**El inicio de nivel con la lista de shaders que viene en la 1.4.0.** Mi PC (RTX 4090), 4K: cada caché se usó primero a 1080p y después a 4K. 1 ejecución de cada; dos ejecuciones con la misma lista varían 30–45 ms en el fotograma de inicio. "La lista anterior de la 1.4" es la de 17,593 pipelines, antes de que entraran las últimas listas de los jugadores.

| Lo que notas | Antes | OWL 1.4 | Dónde, y cuántas ejecuciones |
|---|---|---|---|
| Capítulo 5, el primer inicio a 4K: esperas por compilación de shaders / el fotograma de inicio / el peor fotograma del inicio | 84 / 475 ms / 1,299 ms | **0 / 191 ms / 191 ms** | antes: una versión de la época de la 1.3.0; después: la lista anterior de la 1.4 (la lista final no se ejecutó en este inicio) |
| Capítulo 8, el primer inicio a 4K: esperas por compilación de shaders / el fotograma de inicio | 21 / 582 ms | **0 / 143 ms** con la lista anterior de la 1.4; **17 (34 ms en total) / 262 ms** con la lista final | antes: una versión de la época de la 1.3.0; el inicio con la lista final fue uno de los raros inicios que se quedan cortos de RAM (mira *Lo que todavía puede fallar*) |
| Capítulo 6, el primer inicio a 4K: esperas por compilación de shaders / el fotograma de inicio | 49 (2,183 ms) / 1,309 ms | **0 / 281 ms** | antes: la lista anterior de la 1.4 (las 49 esperas son shaders que le faltan a esa lista; el mantenimiento de Windows ralentizó la precarga de esa ejecución); después: la lista final |
| Capítulo 5, el segundo inicio a 4K con la misma caché: esperas por compilación de shaders / el fotograma de inicio | 0 / 170 ms | **5 (109 ms) / 420 ms** | antes: la lista anterior de la 1.4; después: la lista final, con otro programa ocupado al lado |
| Capítulo 5 a 1080p con una caché nueva: el fotograma de inicio | 84 ms | **94 y 97 ms** | antes: la lista anterior de la 1.4, 1 ejecución; después: la lista final, 2 ejecuciones |

Lo que aportan las últimas listas de los jugadores se ve en el capítulo 6: su primer inicio a 4K ya no espera por shaders. En los capítulos 5 y 8 la lista final no fue más rápida que la anterior en estas ejecuciones sueltas.

| Lo que notas | Antes | OWL 1.4 | Dónde, y cuántas ejecuciones |
|---|---|---|---|
| Paquete de texturas Best a 4K: la memoria máxima del juego | 28.4–29.3 GB | **19.8–20.8 GB** | mi PC (RTX 4090, 32 GB de RAM) |
| Lo mismo: la memoria libre más baja que le queda a Windows (commit libre) | 0.3–0.5 GB | **6.0–6.9 GB** | mi PC |
| Lo mismo: cuánto creció el archivo de paginación | 2–3 GB | **0** | mi PC |
| Primer inicio después de actualizar desde la 1.3: preparación de shaders | un paso nuevo de la 1.4 | **unos 40 s, una sola vez; los inicios siguientes, unos 7–10 s, según el capítulo** | mi PC, SSD rápido, 1 ejecución de cada, el zip final extraído sobre una carpeta de la 1.3.0: 43 s a 1080p con un pico de 3,240 MiB, los inicios siguientes unos 9 s |
| Precarga de shaders en los inicios siguientes, con una caché creada en una sesión anterior | 58–65 s | **unos 7–10 s, según el capítulo** (9.1 s en el capítulo 5 a 4K con la lista anterior de la 1.4, pico de 3.1 GB) | mi PC; antes: 4K, todas las ejecuciones de cuatro bloques de prueba; después: 1 ejecución de cada |
| Primer giro de cámara de un nivel con DLSS activado: peor fotograma, capítulo 2 | 97.1 ms | **25.2 ms** | mi PC, 4K DLSS Rendimiento, 1 ejecución de cada |
| Lo mismo en el capítulo 4 con FOV (campo de visión) 150 | 161.7 ms | **18.3 ms** | mi PC, 1 ejecución de cada |
| Lo mismo con generación de fotogramas DLSS, capítulo 2 con FOV 150 | 194.8 ms | **42.5 ms** | mi PC, 1 ejecución de cada |
| Pausas por shaders en ese primer giro, capítulo 2 | 115 (1,261 ms de espera) | **49** (162 ms) | mi PC, 1 ejecución de cada |
| Primer inicio de nivel con una caché de shaders nueva y FSR a 4K: el fotograma de inicio | 5.3–5.5 s | **336 y 349 ms** | mi PC, prólogo, 3 ejecuciones antes, 2 después |
| Escenas pesadas con FOV 150, 4K DLSS Rendimiento, límite de 60: tiempo perdido esperando a la tarjeta gráfica | 48–59 ms por segundo | **3–13 ms** | mi PC, número de ejecuciones no anotado |
| Lo mismo: el peor fotograma del capítulo 5 | 98 ms | **31 ms** | las mismas ejecuciones |
| Bosque pesado con FOV 150: fotogramas de más de 25 ms en 55 segundos | 37 | **4** | mi PC, capítulo 2, 1080p, número de ejecuciones no anotado |
| La misma escena: FPS con un límite de 60 | 58.2 FPS | **59.7 FPS** | las mismas ejecuciones |
| 4 programas ocupados más en los núcleos del juego | 23.7–30.5 FPS | **59.0–60.0 FPS** (56.5 en los primeros 5 segundos) | mi PC, capítulo 2 con FOV 150, 1 ejecución de cada |
| 16 programas ocupados más, todos los núcleos llenos | 27.5–29.6 FPS, fotogramas de hasta 130 ms | **50.7–52.1 FPS**, fotogramas de hasta 29 ms | mi PC, 1 ejecución de cada |
| Fotogramas mostrados por cada fotograma del juego con la generación de fotogramas de FSR 3.1, capítulo 1, dormitorio | 1.25–1.32 | **2.00** | PC con Linux, número de ejecuciones no anotado |
| Shaders que vienen con OWL | 9,433 variantes, 12,156 pipelines | **12,099 variantes, 19,057 pipelines** | contados en la lista incluida; cómo los conseguimos: nuestros propios recorridos de captura, más 14 listas de jugadores |

Cada fila se midió en un solo PC, indicado en la última columna; en otro hardware los números serán distintos.

### Cómo lo conseguimos, y cómo puedes ayudar

La mayor parte de la mejora al empezar un nivel viene de la lista de shaders que trae OWL. Mi captura automática de shaders (recorridos por los capítulos que anotan cada shader que pide el juego) se mejoró y se pasó por más capítulos y ajustes; los números del inicio de nivel de arriba salen de esos recorridos. Las listas que envían los jugadores muestran combinaciones que mis recorridos nunca ven, en otro hardware y con otros ajustes. Todas las listas de shaders que enviaron los jugadores hasta las 13:15 (hora del este de EE. UU.) del 29 de diciembre de 2026 están en esta versión: 14 listas de 4 jugadores, @Admiralbison (issues #21 y #23), @MonoPhantom (issue #25), @akashraj1988 (issues #30, #33, #34, #37, #41 y #42) y @alinaji97 (issues #32, #35, #36, #38 y #40). Las listas enviadas después entran en la 1.5.

| La lista de shaders incluida | 1.3.0 | 1.4.0 |
|---|---|---|
| Variantes de shaders | 9,433 | **12,099** |
| Pipelines (líneas en la lista) | 12,156 | **19,057** |
| Pipelines distintos en ella | sin contar | **18,894** |
| Listas de shaders de jugadores, enviadas desde la 1.3.0 | ninguna | **14 listas de 4 jugadores** |

**Por favor, sigue enviando tus listas de shaders** para que la próxima actualización cubra todavía más: en el launcher, activa **Preparar mi lista de shaders** y luego envíala desde Inicio con **Enviar con RecompLauncher** o **Enviar en GitHub**. **Ver lo que se envía** muestra antes el archivo exacto: IDs de shaders y ajustes, sin datos personales y sin archivos del juego.

---

## 🚀 Más fluido

- **El primer giro de cámara de un nivel ya no da tirones** (issue #22). (Un *sombreador (shader)* es un pequeño programa que la tarjeta gráfica tiene que construir antes de poder dibujar algo nuevo; construirlo es lo que causa el pequeño tirón.) Con DLSS, FSR o la generación de fotogramas activados, unos 250 shaders que escriben información de movimiento nunca se preparaban por adelantado, así que el juego los construía la primera vez que girabas la cámara: 110–150 pausas de golpe. Ahora OWL los carga durante la preparación previa. Mira la tabla. Cuesta 0.6–1.0 GiB más de memoria durante la preparación. **Medido (mi PC)**, 1 ejecución de cada.
- **Una caché de shaders nueva también recibe esos shaders**, así que tu primerísimo inicio de nivel con un reescalador ya no se congela durante segundos. **Medido (mi PC)**, prólogo, 4K con FSR: el fotograma de inicio está en la tabla. Si activas un reescalador más tarde, OWL añade lo que falta una sola vez en el siguiente inicio: 19.9 s (1 ejecución). El inicio de nivel justo después de ese paso único todavía tuvo 143 pausas por shaders en su primer fotograma (713 ms, 1 ejecución), porque esos shaders son nuevos para tu caché. A partir de ahí ya están.
- **Vienen más shaders con OWL**: 12,099 variantes y 19,057 pipelines, frente a 9,433 y 12,156. Salen de mis propios recorridos de captura por los capítulos (la mayoría de los nuevos son los shaders que usan DLSS y FSR al empezar un nivel), de las listas que enviaron los jugadores (mira *Gracias*) y de mi propia partida por los 10 mapas base de Botzone. Tu caché recoge los nuevos por sí sola en el primer inicio después de actualizar. Tarda unos 40 s, una sola vez (43 s en mi PC con el zip final). Los inicios siguientes tardan unos 7–10 s, según el capítulo.
- **"Share my shader list" ahora conserva los shaders que necesitan los reescaladores.** Antes, cada lista enviada desde una partida a 4K perdía en silencio parte de ellos (tabla de abajo).
- **Las escenas pesadas con un campo de visión amplio van más parejas** (issue #22). El juego se paraba muchas veces por fotograma a esperar a la tarjeta gráfica en escenas como el bosque del capítulo 2. **Medido (mi PC)**: el tiempo perdido en esas esperas, el peor fotograma del capítulo 5 y los fotogramas de más de 25 ms en el bosque están en la tabla.
- **Los vídeos ya no van a miles de fotogramas por segundo.** Con el límite por encima de 60 o desactivado, los vídeos y las pantallas sin escena 3D ahora se limitan a 60. **Medido (PC con Linux)** antes del arreglo: el vídeo de apertura del capítulo 2 llevó la tarjeta gráfica de 46 a 93 °C en unos 90 segundos; los FPS están en la tabla de abajo.
- **Se atrapa un cierre poco frecuente en escenas pesadas** (código de salida 23). Lo vi en 1 de 12 ejecuciones del capítulo 2 con FOV 150. Ahora el juego se recupera en lugar de cerrarse.
- **Cosas más pequeñas al empezar un nivel:** los shaders de teselado se construyen durante la preparación previa (antes costaban unos 22–25 ms cada uno en el primer fotograma), y la forma en que se asigna la memoria del juego en Windows ya no hace que Windows vuelva a traer un tercio de los datos de texturas en el fotograma de inicio. Para el inicio de nivel en su conjunto, mira la tabla del inicio de nivel.

| Lo que notas | Antes | OWL 1.4 | Dónde, y cuántas ejecuciones |
|---|---|---|---|
| Shaders que perdía una lista enviada desde una partida a 4K | 308–322 | **ninguno** | número de ejecuciones no anotado |
| Vídeos con el límite de FPS por encima de 60 o desactivado | 2,000–2,800 FPS con unos 300 W | **limitados a 60** | PC con Linux; después: limitado por diseño, no medido |

## 🧵 El juego ahora deja sitio cuando tu PC está ocupado con otra cosa

**Qué hace.** El juego mantiene cada uno de sus tres hilos gráficos más ocupados en su propio núcleo del procesador, porque así va más rápido. Hasta ahora se quedaba con esos núcleos aunque otro programa los estuviera llenando, y los FPS podían caer a la mitad mientras durara. OWL 1.4 se da cuenta cuando uno de esos núcleos está lleno, deja que Windows ponga los hilos donde haya sitio, y recupera los núcleos por sí solo cuando vuelven a quedar libres.

Lo descubrí en mi propio PC: tramos de 27–37 FPS que duraban 25–110 segundos mientras otro trabajo se ejecutaba en segundo plano, sin que el juego en sí tuviera ningún problema.

**Medido** en mi PC, capítulo 2, FOV 150, 1080p, límite de 60 FPS. Los "otros programas" son programas de prueba que mantienen ocupado el procesador, no un codificador ni un compilador de verdad.

| Otros programas en marcha | Antes (núcleos siempre retenidos) | OWL 1.4 | Ejecuciones |
|---|---|---|---|
| Ninguno | 60 FPS | 60 FPS, núcleos retenidos todo el tiempo | 1 después |
| 1 programa ocupado junto a uno de los tres hilos | 59.3–60.0 FPS | 59.5–60.0 FPS, núcleos retenidos | 1 antes, 1 después |
| 4 programas ocupados en dos de los tres núcleos | 23.7–30.5 FPS | 56.5 FPS durante los primeros 5 segundos, después **59.0–60.0 FPS** | 1 antes, 1 después |
| 16 programas ocupados, todos los núcleos llenos | 27.5–29.6 FPS, fotogramas de hasta 130 ms | **50.7–52.1 FPS**, fotogramas de hasta 29 ms | 1 antes, 1 después |

**Qué no hace.**
- No hace el juego más rápido en un PC que no está haciendo nada más. Ahí no cambia nada: los núcleos se quedan con el juego desde el menú hasta el final del nivel.
- No hace que un PC ocupado vaya tan rápido como uno libre. Con todos los núcleos llenos medí 51–52 FPS, no 60.
- No toca otros programas. No se cierra, frena ni mueve nada, y no cambia ningún ajuste de Windows.
- No es instantáneo. El juego necesita aproximadamente medio segundo para ver que un núcleo está lleno, así que los primeros momentos todavía pueden costar algunos fotogramas lentos. Cuando el otro trabajo termina, el juego puede tardar hasta 30 segundos en recuperar sus núcleos; lo comprueba cada 5 a 30 segundos, y una comprobación puede costar un fotograma lento.

**Un solo PC probado.** Todo esto se ejecutó en un Ryzen 7 5800X3D (8 núcleos, 16 hilos) con Windows 11, en un solo punto del juego, una ejecución por caso. **Sin probar:** procesadores Intel con núcleos P y E, procesadores de 6 núcleos o menos, procesadores sin un segundo hilo por núcleo, y trabajo real en segundo plano como codificar un vídeo.

Si quieres el comportamiento anterior, pon la variable de entorno `GOW3_PIN=hold` (el juego se queda con sus núcleos pase lo que pase). `GOW3_PIN=0` desactiva del todo la fijación de núcleos, como antes. Cuando el juego cede o recupera sus núcleos, game.log lo dice en una línea que empieza por `Threads:`.

## 🖼️ Generación de fotogramas, HDR y límites de FPS

- **La salida HDR ya no se apaga con la generación de fotogramas.** En la 1.3, el HDR se apagaba mientras la generación de fotogramas estaba activada. En la 1.4 las dos cosas pueden estar activadas: está implementado, y **Sin probar** todavía en una pantalla HDR, así que no puedo decirte cómo se ve. Cuesta unos 33 MB de memoria de vídeo por cada fotograma generado a 4K. De paso arreglé un fallo que hacía que los fotogramas generados salieran un 20 por ciento más brillantes que los reales.
- **La generación de fotogramas ahora sí duplica los fotogramas en todas partes** (issues #11 y #31). En escenas como el dormitorio del capítulo 1 se perdían la mayoría de los fotogramas generados y la imagen se veía a saltos. **Medido (PC con Linux)**: mira las tablas. **Medido (mi PC)** a 1440p con un límite de 60: 2.00, y el tiempo entre fotogramas mostrados varió 0.34 ms (desviación estándar).
- **"Frames base del juego"** es un control nuevo junto a la generación de fotogramas: los FPS a los que va el propio juego (**Follow the frame rate limit**, 30, 35, 40, 45, 50, 60, **Unlimited**, **Match my monitor**). Una frase debajo te dice qué obtienes, por ejemplo "The game runs at 40 FPS, you see 80 (frame generation 2x)" (el juego va a 40 FPS y tú ves 80).
- **Con la generación de fotogramas activada y VSync desactivado, OWL ahora elige una forma más estable de mostrar los fotogramas.** Mira la tabla de abajo. Si elegiste tú un modo de presentación, se respeta.
- **Más opciones de límite de FPS:** 30, 45, 60, 75, 90, 120, 144, 240, sin límite, y tres que siguen a tu monitor: Frecuencia del monitor, Mitad de la frecuencia y Justo bajo la frecuencia (138 en una pantalla de 144 Hz, 59 en una de 60 Hz).
- **Consejos de ritmo de fotogramas.** Cuando el juego no puede mantener su límite, el launcher muestra una línea de consejo debajo del límite de FPS. Tu límite guardado nunca cambia. Un ajuste nuevo de Pantalla, **Mi pantalla tiene frecuencia variable (G-Sync, FreeSync o VRR)**, elige qué consejo recibes: Auto, Sí o No. En tarjetas NVIDIA, OWL se lo pregunta al driver. En AMD e Intel todavía no puede preguntar: entonces Auto muestra los dos tipos de consejo, o lo ajustas tú.
- **El límite de FPS por defecto y el ritmo de fotogramas no cambian en la 1.4.** El ajuste *Mi pantalla tiene frecuencia variable* y la línea de consejo solo cambian el consejo que ves. Se probó un modo de límite de FPS adaptativo y se quitó: en mi PC (RTX 4090, capítulo 2 a 4K, límite de 120 con generación de fotogramas) costó un 8–12% de los fotogramas del juego (50.9 FPS del juego frente a 57.3–58.7) y nunca dio un ritmo más regular que el límite normal.
- **Avisos más claros.** El launcher te avisa cuando tus ajustes hacen que el juego vaya por debajo de 40 FPS con la generación de fotogramas, o cuando la activas en una pantalla de 60 Hz (ahí 2x significa un juego a 30 FPS). La generación de fotogramas sigue apagada salvo que la actives tú.
- **AMD Anti-Lag 2** y **FSR 4.1.2 mediante el propio SDK de AMD** están en esta versión, los dos desactivados por defecto. **Sin probar** en Windows: ninguna Radeon los ha ejecutado ahí. **Medido (PC con Linux)**, 2 ejecuciones: con Anti-Lag 2 activado, el registro del juego muestra que el controlador retiene el juego antes de leer la entrada (16.32 ms por fotograma con un límite de 60). No se midió cuánto retraso de entrada ahorra. FSR 4.1.2 funcionó ahí con la versión de Windows con Proton.

| Lo que notas | Antes | OWL 1.4 | Dónde, y cuántas ejecuciones |
|---|---|---|---|
| Fotogramas mostrados por cada fotograma del juego con la generación de fotogramas de FSR 3.1, versión de Windows con Proton | 1.45–1.49 | **2.00** | PC con Linux, dormitorio del capítulo 1, 1080p, límite de 60, número de ejecuciones no anotado |
| Generación de fotogramas con VSync desactivado: FPS de juego / atascos en 3 minutos | 30 FPS / 100 atascos (la opción anterior) | **54 FPS / 10 atascos** | mi PC, 4K nativo, generación de fotogramas DLSS, límite de 120, capítulo 2, número de ejecuciones no anotado |

## 💻 Memoria: tarjetas de 8 GB, PC de 16 GB y 32 GB

### El paquete de texturas Best y la memoria: qué fallaba y qué cambia

**Lo que se podía ver.** Con el paquete de texturas por IA Best activado, el uso de memoria del juego subía a 28–29 GB a 4K. Windows se quedaba sin margen para prometer memoria y ampliaba el archivo de paginación en 2–3 GB. En mi PC de 32 GB el juego mantuvo sus FPS y no se detuvo, pero con menos memoria de sobra de aquí vienen las ralentizaciones, los tirones o un cierre con un mensaje de falta de memoria. La 1.3.0 tenía el mismo problema.

**La causa.** Después de subir una textura del paquete a la tarjeta gráfica, sus datos se quedaban en memoria una segunda vez. La línea que debía devolver esa memoria vaciaba el búfer pero mantenía su tamaño, así que la memoria nunca se devolvía.

**Qué cambia la 1.4.** Esa copia se libera justo después de subirla. La memoria que usan las cargas de nivel para preparar sus subidas también se libera antes: alrededor de 1 GB menos en el pico.

| Lo que notas | Antes | OWL 1.4 | Cómo se midió |
|---|---|---|---|
| La memoria máxima del juego, paquete Best | 28.4–29.3 GB | **19.8–20.8 GB** | mi PC (RTX 4090, 32 GB de RAM), prólogo, 1080p y 4K Calidad, 4 ejecuciones antes y 4 después, por parejas |
| La memoria libre más baja que le queda a Windows (commit libre) | 0.26–0.49 GB | **6.0–6.9 GB** | las mismas ejecuciones |
| Cuánto creció el archivo de paginación | 2.1–3.1 GB | **0** | las mismas ejecuciones |
| FPS en el nivel | 58–60 FPS | 58–60 FPS (igual) | las mismas ejecuciones |
| La memoria máxima del juego con el cambio en la preparación de las cargas de nivel, 1080p / 4K Calidad | 19.8 / 20.7 GB | **18.8 / 19.5 GB** | mi PC, paquete Best, 1 ejecución de cada |

"Antes" es la versión justo anterior a cada arreglo; su código del paquete de texturas era el mismo que el de la 1.3.0. Las imágenes en el mismo punto del recorrido mostraban los mismos objetos y el mismo detalle (las ejecuciones a 4K se mostraron en una ventana de 1080p).

**Límites.** Medido en un solo PC; en otro hardware los números serán distintos. Con 16 GB de RAM el paquete Balanced funciona pero va justo (**Simulado**, tabla de abajo); el paquete Best no se ejecutó con 16 GB y no se promete ahí. En tarjetas con menos memoria de vídeo el juego deja parte del paquete sin cargar.

**El launcher avisa cuando se elige Best con menos de 24 GB de RAM.** Lo dice junto a la elección del paquete, en rojo y negrita y empezando por *Aviso:* (Best necesita unos 21 GB de memoria a 4K, cuánta tiene este PC, y que se recomienda Balanced) y pregunta otra vez: *Usar Máximo de todos modos* (en el launcher en español, Best se llama Máximo y Balanced, Equilibrado). Si confirmas, Best se crea y funciona como antes; Quick y Balanced no cambian. Un reporte de error y el registro del juego dicen entonces que se eligió Best con esa RAM. Windows y Linux informan un poco menos de memoria de la instalada, así que en la práctica el aviso aparece cuando Windows o Linux informan menos de unos 22 GB, es decir, en PC con 16 GB o menos; un PC de 24 GB no recibe el aviso. *Revisar mi equipo* muestra el mismo aviso con los mismos números. En Linux, la línea de *Revisar mi equipo*, la del registro del juego y la del reporte de error se comprobaron en la Steam Deck (1 ejecución de cada una): los 16 GB de la Deck se leen como 15 GB, así que recibe el aviso.

- **Menos tirones en PC de 32 GB con una caché de shaders grande.** Un jugador con una RTX 5090 a 4K y el paquete de texturas Best me mostró un PC donde OWL guardaba shaders en memoria hasta que solo quedaban 2.4 GB de RAM libres. La precarga de shaders ahora deja libre una cuarta parte de tu RAM y se queda con los shaders que más usas; el paquete de texturas se carga en pasos más pequeños (64 MB por fotograma en lugar de 256) y espera mientras haya menos de 2.5 GB libres. **Medido (mi PC)**, 4K, paquete Best, en la pantalla de título: 7.3–8.5 GB de RAM libres después de la precarga. No pude reproducir en mi PC los tirones de ese jugador, así que no puedo demostrar que hayan desaparecido.
- **Tarjetas gráficas de 8 GB a resoluciones altas** (issue #18). La RX 9060 XT de 8 GB de un jugador se cerraba al cargar un nivel a 4K nativo, mientras que a 1440p funcionaba. Ahora OWL devuelve la memoria de vídeo que no usa y lo vuelve a intentar antes de rendirse, reserva menos en tarjetas de menos de 12 GB, y cuenta la memoria propia de FSR 4 (199 MiB más a 2560x1440, **Medido (mi PC)**). El launcher pone en gris los tamaños de imagen que no caben en tu tarjeta, y si un reescalador falla a un tamaño grande, el siguiente inicio usa uno más pequeño y te lo dice en **Revisar mi equipo**. Solo **Simulado**: antes del cambio, un presupuesto de 8 GB en mi PC retenía 3.7–3.9 GB para 2.2 GB en uso. El juego también pregunta al controlador gráfico cuánta memoria de vídeo queda libre antes de usar más: los búferes que ya no caben van a la memoria del sistema, y una textura que no cabe hace primero que el juego devuelva memoria de vídeo sin usar (`GOW3_VRAM_BUDGET_CHECK=0` lo desactiva; en mi tarjeta de 24 GB el registro de la versión final dijo 0 imágenes por encima del presupuesto). **Sin probar** en una tarjeta real de 8 GB.
- **PC con 16 GB de RAM:** las pantallas de carga ya no gastan 2 GiB de una RAM escasa en búferes de subida. **Sin probar** en un PC de 16 GB: solo lo demuestra una prueba unitaria.
- **Cuando Windows rechaza memoria durante la partida, el juego ya no se cierra de golpe.** El paquete de texturas solo usa la memoria que el juego deja libre. Una petición rechazada recupera primero una pequeña reserva mientras el paquete y la caché de texturas devuelven lo que no usan; si aun así no basta, el juego termina con una línea que dice que bajes la resolución de renderizado o el paquete de texturas, y el launcher muestra ese consejo. **Simulado** (mi PC, con una herramienta que limita la memoria del juego por debajo de lo que necesitan 4K con el paquete Best, o 1440p con Balanced, así que el juego no podía funcionar ahí): antes, 4 de 4 inicios se cerraron de golpe; con la 1.4, 4 de 4 terminaron con esa línea. Con una versión anterior del cambio, 1 inicio de 8 todavía se cerró dentro del controlador gráfico, algo que el juego no puede atrapar.
- **16 GB de RAM con un paquete de texturas a 4K** (**Simulado**, tabla de abajo): el paquete Balanced funciona, va justo y el archivo de paginación crece. El paquete Best no se ejecutó con 16 GB y no se promete ahí: usa un paquete más pequeño con 16 GB. (Un archivo de paginación que no puede crecer es un riesgo sin probar.)
- **Cuando se acaba la memoria, el mensaje dice qué memoria se acabó.** Si el límite es tu archivo de paginación y no tu RAM, OWL ahora lo dice (issue #5).

| PC de 16 GB simulado, prólogo a 4K | La memoria máxima del juego | La memoria libre más baja que le queda a Windows | Crecimiento del archivo de paginación | Ejecuciones |
|---|---|---|---|---|
| Sin paquete, FSR Calidad | 11.8 GB | 511 MiB | 2.1 GB | 1 |
| Sin paquete, FSR a resolución completa | 12.8 GB | 22 MiB | 4.1 GB | 1 |
| Paquete Balanced, FSR Calidad | 13.9 GB | 59 MiB | 4.1 GB | 1 |

**Simulado**: mi PC (32 GB de RAM, una tarjeta de 24 GB) con una herramienta que deja solo 16 GB de memoria libre para el juego; no es un PC de 16 GB de verdad. En todas las ejecuciones el juego siguió vivo e iba a 58–60 FPS en el nivel, y Windows se quedó sin memoria libre y amplió el archivo de paginación.

## 🐧 Linux

OWL ahora tiene una **versión nativa para Linux**: sin Wine, sin Proton. **Medido (PC con Linux)** significa un solo PC, y nadie se sentó delante con un ratón: el launcher se manejó con un script.

- **Descarga:** `KillzoneShadowFall-OWL-1.4.0-linux-x86_64.tar.gz`, 111,167,846 bytes, SHA-256 `fc9101263141a898e21e9793a0427022688f845670a67d1d241e2eccc8c8a40d`.
- **Instalación:** descomprime el paquete y ejecuta `install.sh`. Se instala en `~/Games/KillzoneShadowFall-OWL` sin root. `undo-update.sh` deshace una actualización, `uninstall.sh` lo desinstala. **En Linux no hay actualización automática.**
- **El launcher se abre como una página en tu navegador.**
- **Igual que en Windows:** los menús del juego y la pestaña OWL de sus Opciones; trucos, cámara libre, modo foto y tercera persona; el campo de visión, los límites de FPS y los topes de 60 FPS para menús y vídeos; la preparación previa de shaders; el sonido; el escalado con FSR 4 y FSR 3.1 hasta 4K; AMD Anti-Lag 2; Botzone; la generación de fotogramas de FSR 3.1 (2.00 fotogramas mostrados por cada fotograma del juego, mira arriba); un DualSense con cable USB.
- **Simulado en Linux:** la gestión de la memoria de vídeo para tarjetas de 8 GB, limitando la tarjeta de 16 GB.
- **Los paquetes de texturas con IA se pueden crear en Linux**, y un paquete creado en Windows también se carga. Las imágenes son muy parecidas a las de Windows (**Medido** en 36 texturas: de 45 a 51 dB de media, el más bajo 37.7 dB; no se compararon una al lado de la otra). **Estimado, no medido:** unos 7 minutos, 4 horas o 4.5 horas para los tres presets en el PC con Linux. Estos tiempos se calcularon a partir de una creación de 60 texturas; todavía no se ha creado en Linux ningún paquete Balanced o Best completo.
- **En gris en Linux, con el motivo:** DLSS, XeSS y FSR 4.1.2. Necesitan archivos de Windows. FSR 4.1.2 sí funciona con la versión de Windows de OWL con Proton (**Medido (PC con Linux)**).
- **No demostrado en Linux:** tarjetas gráficas NVIDIA e Intel; cualquier sistema que no sea Bazzite; HDR (necesita que el juego se inicie desde el Modo Juego de Steam); un DualSense por Bluetooth; sesiones largas; cualquier cosa que una persona haga con el ratón.

Esto se apoya en el empaquetado para Linux de Lesca y en los forks de locossaurorex, TheRhysWyrill, HilistonGit, darokk y deadcoalminer. Gracias.

## 🕹️ Steam Deck

**Qué descargar:** en una Deck, usa el paquete de Linux (`KillzoneShadowFall-OWL-1.4.0-linux-x86_64.tar.gz`) e instálalo en el Modo Escritorio como dice su `README-Linux.md`. Lleva el perfil de Deck; no hay una descarga aparte para Deck.

**Instalado e iniciado en la Steam Deck (Deck LCD, 1 ejecución, con un paquete candidato que tenía la lista de shaders anterior de la 1.4):** una instalación nueva (*Installed: OWL 1.4.0*, 273 MB), el perfil de Deck aplicado solo (720p con FSR 1, 30 FPS, sin FSR 3.1 ni generación de fotogramas, un presupuesto de memoria de vídeo de 4 GB), la primera escena del capítulo 1 a 30 FPS, y `uninstall.sh --keep`, que quitó el programa y conservó la carpeta `user`. **El primer inicio de todos tarda unos 3 minutos mientras se preparan los shaders:** 19.7 s para añadir a la caché nueva 11,029 shaders y 16,199 de sus 17,593 pipelines, 49.8 s para construir 16,038 de esos pipelines y después el menú. La preparación del segundo inicio tardó 2.6 s.

**Actualizado en la Steam Deck con este paquete (Deck LCD, 2026-12-29, 1 ejecución):** `install.sh` como actualización sobre una instalación anterior de la 1.4, `undo-update.sh` de vuelta a ella y la actualización otra vez pasaron 12 de 12 comprobaciones, con la carpeta `user` sin cambios cada vez; el juego actualizado llegó al menú en 8 s. El paquete anterior pasó las mismas 12 comprobaciones (1 ejecución).

En una Deck, OWL elige su propio perfil: 720p escalado a la pantalla de la Deck con FSR 1, un límite de 30 FPS, VSync y el regulador de ritmo de fotogramas activados. **Medido (Deck LCD)**, enchufada al cargador:

| Dónde | Resultado | Ejecuciones |
|---|---|---|
| Escena con multitud del capítulo 5, sin límite | unos 32 FPS (31.8 a 32.7), con el chip en su límite de 15 W | 5 |
| La misma escena con el límite de 30 | mantuvo 30 | 3 |
| 15 minutos en ese capítulo con el límite de 30 | mantuvo 30, chip a 85 °C, ventilador a unas 5,900 rpm | 1 |
| Primera escena del capítulo 1 | bajó a 22 a 28 FPS durante unos 35 segundos | 2 |
| El segundo capítulo de la lista, sin límite | 53 FPS (53.5 y 54.0) | 2 |
| Pantalla ajustada a 40 Hz, escenas pesadas | 24 a 32 FPS, nunca 40 | 2 |
| La imagen a 1080p como en PC, la vista más pesada | 22 FPS (22.4 y 22.5) | 2 |
| Primera escena del capítulo 1 tras una instalación nueva de ese paquete, con el límite de 30 (2026-12-29) | 30 FPS (media 29.7, mínimo 25.8), 1 espera por compilación de shaders de 54 ms, chip a 74 °C como máximo | 1 |
| De pulsar Start (Normal) al capítulo 1, la misma instalación | 85 s | 1 |
| La apertura del capítulo 1, 90 s desde 15 s después de empezar a jugar, con el límite de 30, con el parche de 720p que se publica (2026-12-29, en un gamescope sin pantalla) | se mantuvo en 30 (un fotograma cada 33.3 ms) | 3 (1 con este paquete, 2 con el anterior) |

| Opción | El perfil del Deck | En su lugar | Ejecuciones |
|---|---|---|---|
| FSR 3.1 en lugar de FSR 1, la vista pesada | 32 FPS | **28 FPS** (más lento) | 1 |

- Bajar los ajustes gráficos gana aproximadamente 1 FPS en la escena con multitud. Ahí la Deck está en su límite de energía.
- **Agregar a Steam** en el launcher pone el juego en tu biblioteca, con configuraciones de controles para la Deck e iconos de botones al estilo de Steam.
- **No demostrado en la Deck:** una Deck OLED (nunca se ejecutó); la Deck en las manos (botones, sonido, el launcher en el Modo Escritorio); la duración de la batería (ningún número); la generación de fotogramas; una partida completa. La comprobación de instalación de arriba se ejecutó en un gamescope sin pantalla: nadie miró la pantalla de la propia Deck ni escuchó, y el juego no se inició desde un acceso directo de Steam. Tampoco se probaron allí: el botón de carpeta del launcher, los botones de la propia Deck, *Agregar a Steam* con la 1.4.0, una actualización o `undo-update.sh` sobre una instalación anterior en la Deck, jugar con batería y jugar más allá del primer minuto.

## 🎮 Mando

- **Los gatillos adaptativos del DualSense ahora sí cambian según el arma.** En la 1.3, OWL no podía saber qué arma llevabas, así que varias armas tenían una sensación equivocada (los subfusiles se sentían como el fusil). Ahora los subfusiles se sienten como subfusiles, los fusiles de francotirador como fusiles de francotirador y el revólver como una pistola, y una granada ya no convierte R2 en el lanzagranadas. También hay un estilo experimental nuevo, por modelo de arma, desactivado por defecto. **Sin probar**: cómo se siente en un mando de verdad.
- **Mandos sin touchpad** (Xbox y otros): mantén pulsado **L3** y pulsa la **cruceta** para los cuatro comandos de OWL que dan los deslizamientos del touchpad en un DualSense. Probado solo con un mando virtual, todavía no con un mando Xbox real.
- **Cualquier otro mando:** **Configurar mando** en el launcher asigna los botones de mandos genéricos y de mandos DirectInput más antiguos.
- **Agregar a Steam** llama al acceso directo "Killzone Shadow Fall", para que las herramientas de portadas lo encuentren, e incluye siete configuraciones de Steam Input (Deck, Steam Controller, Xbox, DualSense, DualShock 4, Switch Pro, genérico). La configuración del Steam Controller se hizo sin tener el mando.
- **DualSense y Steam:** una nota en el launcher ahora te dice que las funciones del DualSense necesitan Steam Input desactivado para este juego.

## 🧰 Launcher

- **Un diseño más simple.** Cinco páginas: Jugar, Gráficos, Controles, Ayuda y revisión, Avanzado. La página Jugar tiene **Ajustes rápidos** (preset, reescalador, generación de fotogramas, límite de FPS, paquete de texturas). Gráficos tiene tres pestañas: Imagen, Pantalla y sonido, Rendimiento. Ningún ajuste cambió de significado, y la Vista clásica no se ha tocado.
- **Primera configuración.** Un asistente corto: elige la carpeta del juego, revísala y haz una **prueba de 60 segundos** (o sáltala). La prueba inicia sola una partida de Botzone y propone ajustes para tu PC. No se guarda nada hasta que haces clic en **Usar estos ajustes**, y se puede deshacer.
- **Volver atrás viene incluido.** Ahora una actualización conserva la versión que tenías. **Avanzado > Versión anterior** te lleva de vuelta, con tus ajustes de antes de la actualización o los de hoy.
- **Actualizaciones más seguras.** Una actualización descargada tiene que coincidir con el SHA-256 que indica su release, o no se instala nada.
- **Los presets de paquetes de texturas muestran cuánto tardan** en las tarjetas que medí (RTX 4090: 5 minutos, 3.5 horas o 4 horas). Las demás tarjetas no muestran una estimación: no voy a inventármela.
- **¿Dos tarjetas gráficas?** Avanzado tiene **Tarjeta gráfica del juego**.
- **Una lista completa de las licencias de terceros** viene ahora en la carpeta `licenses`.

## 🎨 Imagen

- **Ajustes de imagen:** brillo, contraste, saturación y gamma, en directo mientras juegas; nitidez con RCAS o CAS; un **Filtro para daltonismo** (protanopía, deuteranopía, tritanopía, con un control de intensidad); y **Área del HUD** de 90 a 100 % para pantallas que cortan los bordes. Con todo en sus valores por defecto, la imagen es exactamente igual que antes.
- **Calidad de sombras** (experimental): estándar, alta, ultra, máxima. Cuesta 14, 54 o 110 MiB más de memoria de vídeo.
- **Bordes de sombra más suaves** (experimental, desactivado): para los bordes duros de las sombras a lo lejos (issue #26). **Sin probar**: todavía no lo he comparado en pantalla.
- **Los paquetes de texturas con IA ahora cubren las texturas que cambió la actualización del juego.**

## 🧪 Gráficos Intel: versiones de prueba, nada confirmado

Hay dos reportes abiertos: imagen negra en un portátil con Core Ultra (issue #14) y puntos blancos en una Arc A750 (issue #29). OWL ahora tiene un modo de **Compatibilidad Intel**, que se activa solo en tarjetas Intel, y se hicieron tres rondas de versiones de prueba para quienes reportaron los fallos. La tercera lleva dos posibles arreglos, porque no tengo una tarjeta Intel para saber cuál es el correcto. **No hay nada confirmado como arreglado en hardware Intel.** Si tienes una Arc o un Core Ultra, *Se busca ayuda* es para ti.

## 🧯 Arreglos, por issue

- **#24, y "Won't launch" en RecompLauncher:** OWL ya no necesita los enlaces simbólicos de Windows para juntar el juego y su actualización. Funciona con enlaces duros, rutas largas, unidades exFAT y carpetas compartidas en red, y lo dice con palabras claras cuando Windows se niega. **Sin probar** en una unidad exFAT real.
- **#28, copia europea (CUSA00002), "error code 3":** el launcher ahora puede apartar los archivos de idioma. **Sin probar**: no tengo una copia europea. Está hecho a partir del registro de quien lo reportó.
- **#5 y #19, copias que se paran al empezar:** algunas copias del juego cargan un archivo llamado `dlcldr.prx`. OWL ahora responde a la llamada en la que se paraban esas copias, y el launcher explica la parada con palabras claras. **Sin probar**: no tengo una copia así, así que todavía no sé si esos dos reportes están arreglados.
- **#22:** los tirones del primer giro y el campo de visión amplio, arriba.
- **#18:** tarjetas de 8 GB, arriba.
- **#11 y #31:** generación de fotogramas, arriba.
- **#14 y #29:** Intel, arriba. Siguen abiertos.

## 🔎 Para curiosos: diagnóstico

- **Revisar mi equipo** anota datos simples sobre los archivos de tu juego (tamaños y sumas de comprobación, nunca los archivos) y te dice cuándo conviene abrir un issue.
- **Repetición de cierres:** OWL guarda en tu PC lo que hiciste con el mando en las últimas 5 sesiones, para poder reproducir un cierre. Nada sale de tu PC.
- **game.log** tiene líneas nuevas: un resumen del ritmo de fotogramas cada 30 segundos, `GPU busy:`, tus ajustes al empezar, y `Threads:` cuando el juego cede o recupera sus núcleos.

## ⚠️ Lo que todavía puede fallar

- **Todavía puede haber pausas por shaders la primera vez que te encuentras con algo nuevo**, sobre todo en Botzone y en multijugador. **Medido (mi PC)** con la caché vacía y el paquete de texturas desactivado: 26 construcciones de shaders en 19.5 minutos a lo largo de 10 capítulos, y 201 en 21.4 minutos a lo largo de los 10 mapas base de Botzone. Eso fue con una lista algo más pequeña que la que viene incluida.
- **El inicio de un nivel todavía tiene una congelación corta**, más corta que antes: mira la tabla del inicio de nivel.
- **Rara vez, un inicio de nivel se queda corto de RAM.** Cuando la caché propia del controlador gráfico perdió parte de los shaders de OWL, OWL los carga de sus propias copias guardadas, y ese inicio necesita mucha más memoria: en mi PC de 32 GB hasta 11.7 GB en lugar de unos 3 GB. OWL deja entonces algunos shaders para construirlos en el juego, así que ese inicio tiene más esperas por shaders, y puede aparecer el aviso de poca memoria. Pasó en 4 de 172 inicios de prueba, también con listas de shaders anteriores; en los dos más recientes el juego siguió funcionando. No está arreglado en la 1.4.0, que trae una pequeña protección en este camino: la precarga de shaders ahora pasa a sus copias guardadas solo después de dos grupos lentos de 64 shaders seguidos, no de uno (en mi PC un solo grupo lento la había hecho cargar miles de copias guardadas de unos 2 MiB cada una, sin ganar velocidad). Solo está probada con pruebas unitarias y nunca se probó en el juego, porque no se pudo provocar a propósito una caché del controlador que haya perdido shaders; no arregla este inicio.
- **Con mucha carga en segundo plano, el juego va más lento que en un PC libre**: 51–52 FPS en lugar de 60 con todos los núcleos llenos, en mi PC.
- **Steam Deck:** el objetivo son 30 FPS, y la primera escena del capítulo 1 baja de ahí.
- **El texto a 720p en pantallas 16:10, la Steam Deck incluida:** A 720p en una pantalla 16:10, como la de la Steam Deck (1280x800), el pie del menú y el consejo de la pantalla de carga pueden quedar demasiado arriba o cortados (el botón Seleccionar, desplazado a la izquierda). No se ha visto en pantallas 16:9. Se probó un arreglo solo para la Deck: cuesta unos 8 FPS con el preajuste de 30 FPS, así que no se incluyó; para la 1.5 está previsto un arreglo mejor.
- **Gráficos Intel:** puede seguir habiendo imagen negra o puntos blancos.
- **La página Benchmark** todavía no tiene botón para ejecutarla. Sigue oculta hasta que pase una ejecución completa.

## 🚫 Sin probar

Nadie ha probado esto. Si lo haces tú, cuéntame cómo te fue.

- **Windows:** cualquier tarjeta gráfica AMD o Intel, así que también AMD Anti-Lag 2 y FSR 4.1.2 en Windows, y el modo de Compatibilidad Intel; una tarjeta gráfica real de 8 GB o 16 GB; un PC con 16 GB de RAM; procesadores Intel con núcleos P y E y procesadores de 6 núcleos o menos, para el nuevo reparto de núcleos; una unidad exFAT real; Windows 10.
- **Linux:** tarjetas gráficas NVIDIA e Intel; cualquier sistema que no sea Bazzite; DLSS y XeSS con Proton; HDR; un DualSense por Bluetooth; el launcher usado por una persona con clics.
- **Steam Deck:** una Deck OLED; la Deck en las manos; la duración de la batería o cualquier partida con batería; la generación de fotogramas; una partida completa; el juego en la pantalla de la propia Deck o iniciado desde un acceso directo de Steam; el botón de carpeta del launcher; los botones de la propia Deck; *Agregar a Steam* con la 1.4.0; jugar más allá del primer minuto.
- **Copias del juego:** una copia europea; una copia que necesite `dlcldr.prx`.
- **Mandos:** la sensación de los gatillos por modelo de arma; los deslizamientos con L3 + cruceta en un mando de verdad; la configuración del Steam Controller en un Steam Controller.
- **Imagen:** la salida HDR junto con la generación de fotogramas, vista en una pantalla HDR; Bordes de sombra más suaves; Calidad de sombras comparada en pantalla.
- **El aviso de Best:** una persona que pulse *Usar Máximo de todos modos* en la Steam Deck (allí un script escribió la confirmación; el clic se probó en Windows con una versión anterior); un PC con 16 GB de RAM que no sea la Deck; un paquete Best real en la Deck; jugar mucho rato con Best con 16 GB de RAM (solo están probados el aviso y las líneas del registro).
- **Lo que cubrió la prueba del zip final de Windows** (mi PC con una RTX 4090, 1 ejecución de cada): una instalación nueva llegó al capítulo 2 a 4K con FSR 3.1 y la generación de fotogramas de FSR 3.1 2x (59.1 FPS) y con DLSS y la generación de fotogramas de DLSS 2x (64.8 FPS); una actualización desde la 1.3.0 extrayendo el zip sobre la carpeta (mira *Actualizar*); un controlador simulado que no puede crear algunos pipelines de shaders, el fallo del #39: el juego siguió funcionando en el capítulo 2 a 66.2 FPS, dejó fuera los 487 pipelines de la precarga y los 9 de dibujo que rechazó, y nunca se detuvo. Fue una simulación solo en mi tarjeta, nunca en una RX 9070 XT real. El texto en español de la pestaña OWL de las Opciones del juego cabe en su botón a 1080p y a 4K.
- **Fuera de la prueba del zip final de Windows** (versiones anteriores sí ejecutaron algunas de estas cosas): la página de OWL que abre el botón de esa pestaña, y ese texto a 720p; FSR 4; XeSS; la generación de fotogramas DLSS 3x y 4x (necesita una RTX 50); HDR; la pantalla completa exclusiva; el botón de actualización del launcher y **Avanzado > Versión anterior** (solo se probó extraer el zip sobre la carpeta); que una partida guardada de la campaña o un paquete de texturas pasen la actualización (solo se comprobaron los ajustes y la partida guardada del perfil); crear un paquete de texturas; más de 40 segundos de juego en el capítulo 2 por ejecución; una caché de la 1.3.0 llenada jugando (la caché de la prueba salió del propio primer inicio de la 1.3.0); otras tarjetas gráficas; un PC con 16 GB de RAM (solo se comprobó el texto del aviso, en una versión anterior).
- **Paquete de texturas Balanced a 4K en una tarjeta de 16 GB:** no se ha medido en Windows con esta versión. **Medido** en Linux con una versión anterior de la 1.4 y una tarjeta de 16 GB (RX 9070 XT, 5 minutos del capítulo 1, 1 ejecución de cada): Balanced se mantuvo en 60 FPS a 4K con FSR 4 Calidad sin aplazar ninguna carga de texturas, y a 4K a tamaño completo con un límite de 30 FPS aplazó 32 cargas en 5 minutos. El paquete Best no cabía ahí (1,537 cargas aplazadas en 5 minutos ya a 1080p); solo se ha ejecutado completo en mi tarjeta de 24 GB.

## 🛠️ En qué estoy trabajando

Todavía no está en esta versión:

- Un camino más rápido en el hilo de comandos gráficos está demostrado en 60 ejecuciones y sigue desactivado en la 1.4. Es candidato para la 1.5.
- Para la 1.5: un límite de memoria (4096 MiB) para los shaders cargados de las copias guardadas de OWL, y averiguar por qué la caché propia del controlador de NVIDIA pierde shaders (la causa del raro inicio corto de RAM).
- Para la 1.5: que el texto quepa a 720p en pantallas 16:10 (la Steam Deck) sin bajar los FPS.

## 🙋 Se busca ayuda

- Quienes tengan **Intel Arc y Core Ultra**: los issues #14 y #29 te necesitan.
- Quienes tengan **AMD Radeon** con Windows: ¿funciona Anti-Lag 2? ¿Y FSR 4.1.2?
- **Tarjetas gráficas de 8 GB y 16 GB**, y **PC con 16 GB de RAM**.
- Jugadores de **Linux** con cualquier cosa que no sea Bazzite con una Radeon.
- Jugadores de **Steam Deck**, sobre todo de **OLED**: ¿qué tal se juega en las manos, y cuánto dura la batería?
- **Cualquiera con la copia europea**, o con cualquier copia que no sea la de EE. UU. 01.81 CUSA00190.
- **Listas de shaders**, sobre todo de Botzone y multijugador.

**Cómo ayudar (todo con clics, sin línea de comandos):**
1. Juega un rato: unos cuantos capítulos, con algo de combate y escenas de vídeo.
2. **Para enviar un reporte:** abre **Ayuda y revisión** y haz clic en **Crear archivo de soporte**. Si quieres ver lo que hay dentro, haz clic antes en **Ver qué se envía**. Después abre un issue nuevo en GitHub (el formulario **"Hardware report"** o **"Bug report"**), arrastra el zip y cuéntame qué tarjeta gráfica tienes y qué pasó.
3. **Para compartir tu lista de shaders:** en la página principal del launcher, busca **Ayuda a que OWL vaya más fluido** y haz clic en **Enviar en GitHub**. Se abre el formulario ya preparado **"Shader list"**; arrastra el archivo y envíalo. Solo lleva IDs de shaders: ningún dato personal, ningún archivo del juego.

## ⬆️ Actualizar y volver atrás

- **Actualizar desde la 1.3.0 en Windows:** usa el botón de actualización del launcher, o descarga el zip de abajo y **extráelo sobre tu carpeta de OWL**. Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan. **Medido (mi PC)**, extrayendo el zip final sobre una carpeta de la 1.3.0, 1 ejecución: se conservaron todos los ajustes de la 1.3.0 (las 81 líneas de `settings.ini` y las 53 claves de `launcher.json`), se añadieron 13 ajustes nuevos y la partida guardada del perfil quedó idéntica byte a byte. El primer inicio después de la actualización estuvo listo 56 s después de abrir el launcher (43 s de ellos preparando shaders); los inicios siguientes tardaron unos 9 s.
- **El primer inicio después de actualizar desde la 1.3 prepara los shaders durante unos 40 s, una sola vez.**
  - **Qué verás:** antes del menú, una pantalla de carga titulada **Shader preloading**, con una barra y contadores.
  - **Por qué:** la 1.4 comprueba si tu caché de shaders se llenó alguna vez con la lista que viene con OWL. Una caché que solo se llenó jugando (por ejemplo, después de un inicio en modo de poca memoria) recibe la lista ahora, para que esos shaders ya no haya que construirlos en mitad de un nivel. No se quita nada de tu caché.
  - **Cuánto tarda:** unos 40 s, una sola vez: 43 s en mi PC con el zip final extraído sobre una carpeta de la 1.3.0, a 1080p. Si después activas un reescalador o la generación de fotogramas, ese primer inicio añade sus shaders una vez más (unos 5 s). Los inicios siguientes tardan unos 7–10 s, según el capítulo (unos 9 s después de esta actualización; 9.1 s en el capítulo 5 a 4K). Medido en un PC con un SSD rápido, 1 ejecución de cada; con un disco o una CPU más lentos tarda más.
  - **En una Steam Deck** (una instalación nueva, 1 ejecución): el primer inicio de todos tarda unos 3 minutos mientras se preparan los shaders; la preparación del segundo inicio tardó 2.6 s.
  - **Memoria:** este inicio llega como máximo a unos 3 GB de memoria; los inicios siguientes, a unos 3.0–3.2 GB con la lista final (1 ejecución de cada). Un tipo raro de inicio necesita mucho más: mira *Lo que todavía puede fallar*.
  - **Pasa una sola vez.** Los inicios siguientes se lo saltan.
  - **Si parece que se ha quedado colgado:** espera. Está leyendo los archivos de tu juego y escribiendo shaders. Cerrar el juego en mitad de este paso es seguro: el siguiente inicio termina el trabajo. El shader que se estaba construyendo en ese momento se deja fuera y se construye más tarde, cuando el juego lo necesite.
  - **Para desactivarlo:** define la variable de entorno `GOW3_WARMUP_LATE_SEED=0`. El juego arranca entonces como antes y construye esos shaders mientras juegas, lo que significa más pausas cortas en un nivel.
- **¿Quieres volver a la 1.3.0?** Abre **Avanzado > Versión anterior**. Con un clic, OWL puede descargar `KillzoneShadowFall-OWL-1.3.0-windows.zip` (180,158,642 bytes) desde la release 1.3.0 en GitHub, y comprueba que es exactamente el archivo publicado antes de instalar nada.
- **En Linux:** ejecuta el `install.sh` del paquete nuevo. La versión anterior se guarda como `app.previous`, y `undo-update.sh` te lleva un paso atrás.

## ❤️ Gracias

**A todos los que enviaron una lista de shaders que viene en la 1.4:**
@Admiralbison · @MonoPhantom · @akashraj1988 · @alinaji97

**A todos los que con sus reportes dieron forma a esta versión:**
- @duke912: los tirones con FOV 150 (#22), que llevaron a tres arreglos distintos
- @MonoPhantom y @edinwolf: la generación de fotogramas que seguía sintiéndose como 30 FPS (#11, #31)
- @challengeriver: los cierres en tarjetas de 8 GB (#18)
- @jefsaylo: el juego que no arrancaba desde una carpeta compartida en red (#24)
- @ppmeis: la copia europea (#28)
- @gitsjd y @markusdev: las paradas después del paso de shaders (#5, #19)
- @Kindrede-Lab y @ghdfjkgh10: por probar versión tras versión en gráficos Intel (#14, #29)
- el jugador de la RTX 5090 cuyo registro mostró la falta de memoria en los PC de 32 GB

**Y a la gente sobre la que se apoya todo esto:**
- **Lesca**, por el port de Killzone Shadow Fall para PC sobre el que está hecho OWL, y por el empaquetado para Linux.
- **locossaurorex**, **TheRhysWyrill**, **HilistonGit**, **darokk** y **deadcoalminer**, cuyos forks son la base del trabajo para Linux y Steam Deck.
- El **equipo de shadPS4**, por el núcleo de vídeo.
- **BlackPope215** y **Arsh Kumar Singh**, por el trabajo en stream-out y los arreglos del procesador.
- **Felipe Prado** (SpartanPort), la base del port de Lesca.
- **Supermedo**, **deadinside28**, **Mevlock**, **HayatoG**, **clearfeather**, **pearlxcore** y **Marakesch**, como en el README.
- **NVIDIA** (DLSS y Reflex), **AMD** (FidelityFX FSR 3.1, FSR 4 gracias al trabajo de FireBurn con Vulkan, y Anti-Lag 2) e **Intel** (XeSS, cuya propia DLL viene en el zip bajo la licencia de Intel), por sus SDK.
- **Microsoft** (DirectXTex), **Real-ESRGAN** y **ncnn**, por las herramientas detrás de los paquetes de texturas con IA.
- Por el trabajo con el DualSense: el TriggerEffectGenerator de **Nielk1** (MIT), **SDL** (zlib) y **SpartanPort** (GPL).
- **Claude** (Anthropic), a través de Claude Code, por código, arreglos y documentación bajo mi dirección.
- **Todos los que probaron, comentaron, compartieron un registro o simplemente dieron las gracias.**

Buena caza. 🦉
— Buser

---

### Archivos de terceros
El zip incluye en `bin` los archivos DLSS de NVIDIA (`nvngx_dlss.dll`, `nvngx_dlssg.dll`) y el archivo XeSS de Intel (`libxess.dll`).
Estas bibliotecas de reescalado son archivos de terceros aparte, con sus propias licencias; puedes borrarlas.
Las licencias de todos los archivos de terceros están en la carpeta `licenses`, con una lista en `licenses\THIRD-PARTY-NOTICES.md`.

### Análisis de virus
El zip: `KillzoneShadowFall-OWL-1.4.0-windows.zip`, 184,761,178 bytes.
SHA-256 del zip: `deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116`
VirusTotal: [el zip de Windows, 0 de 58 motores lo marcaron](https://www.virustotal.com/gui/file/deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116). También analizados: [el paquete de Linux, 0 de 57](https://www.virustotal.com/gui/file/fc9101263141a898e21e9793a0427022688f845670a67d1d241e2eccc8c8a40d) y [el archivo de la Steam Deck, 0 de 58](https://www.virustotal.com/gui/file/bd5c2103284c0e26a91b5baecefd4d7c7c5028fd2e5ece875fed291f2c1da518).
