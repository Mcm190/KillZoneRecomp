> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall: la **versión de EE. UU. 01.81 (CUSA00190)** es la que uso para probar. Puedes probar con otras regiones, pero yo no puedo probarlas.
>
> OWL es software libre bajo la **GNU GPL v2 o posterior**, igual que el port de Lesca sobre el que está hecho. Todos los créditos originales se mantienen.

## OWL 1.4.1

**In English:** [release notes 1.4.1](https://github.com/buser2/killzone-shadowfall-owl/blob/main/docs/release-notes/OWL-1.4.1.md)

Hola, soy Buser. Una actualización pequeña de la 1.4.0 con dos arreglos. En 4K con **Resolución completa (DLAA)**, en algunas salas faltaba una franja de luces: arreglado. Y FSR 4 ahora viene en todas las descargas, así que también funciona cuando inicias el juego desde Steam.

Cómo lo probé, igual que en la 1.4:
- **Medido (mi PC)**: GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB de RAM, Windows 11.
- **Medido (PC con Linux)**: Bazzite, Radeon RX 9070 XT (Mesa), Ryzen 7 5800X3D.
- **Sin probar**: nadie lo ha probado todavía. La lista está más abajo.

---

## 🎨 Qué cambió

| Qué cambió | Por qué | A quién ayuda |
|---|---|---|
| **En 4K con Resolución completa (DLAA), vuelven las luces de la parte de abajo de la pantalla.** Se acabó la línea marcada que cruzaba la imagen por la mitad, con la mitad de abajo más oscura. | El juego decide qué luces llegan a cada cuadradito de la pantalla con un mapa de profundidad que solo sirve para una imagen de 1080p. Por encima de 1080p leía más allá del final de ese mapa y perdía la mayoría de las luces de la mitad de la pantalla hacia abajo. OWL ahora le da a cada parte de la pantalla la parte correcta del mapa. | A todos los que juegan con **Resolución completa** por encima de 1080p: en 4K, y también en 1440p y 1800p, donde pasaba lo mismo más abajo en la pantalla y se notaba menos. |
| **A 1080p o menos no cambia nada.** | A 1080p el mapa sí sirve, así que OWL deja el resultado del propio juego. | A quienes juegan a 1080p, y en 4K con **Nativo (escena 1080p)**, **Calidad**, **Equilibrado**, **Rendimiento** o **Ultra rendimiento**: esos dibujan la escena 3D a 1080p o menos, así que nunca tuvieron la línea. |
| **FSR 4 viene en todas las descargas, así que también funciona cuando el juego arranca sin el launcher** (desde un acceso de Steam, desde RecompLauncher o con `--play`). Si aun así FSR 4 no puede arrancar, el juego ahora lo dice en pantalla. | Hasta ahora la descarga traía solo una parte de los archivos de FSR 4; el launcher bajaba el resto (unos 30 MB) cuando pulsabas su botón **Descargar**. Un juego iniciado de otra forma no tenía FSR 4 y usaba FSR 3.1 sin avisar. Ahora vienen los 189 archivos, cada uno comprobado con su SHA-256 al hacer la descarga. Si aun así FSR 4 no puede arrancar (un archivo borrado, una tarjeta que no puede usarlo), un mensaje en la esquina inferior derecha lo dice durante 10 segundos e indica qué usa el juego en su lugar. | A todos los que eligen FSR 4, sobre todo en Linux y en la Steam Deck, donde es habitual iniciar desde Steam. La fila **Archivos de FSR 4** del launcher ahora simplemente dice **Instalados**; su botón **Descargar** sigue ahí para recuperar un archivo que falte. La descarga pesa unos 9 MB más. El perfil de la Steam Deck sigue usando FSR 1; los archivos de FSR 4 solo se usan si eliges FSR 4 tú mismo. |

**Medido (mi PC)**, la sala con niebla del capítulo 3 (sección 4) en 4K con DLAA: la línea desaparece, y la columna, los estantes y el holograma de abajo vuelven a estar iluminados. El costo es tan pequeño que no se puede medir (9–11 ms de tarjeta gráfica por fotograma, con y sin el arreglo). También comparé los capítulos 4, 8 y 9, la azotea del prólogo, y las imágenes a 1080p, 1440p, 1800p y ultrawide con y sin el arreglo: ningún otro cambio.

**Medido (PC con Linux)**, el mismo sitio en 4K con Resolución completa: la línea también desaparece, sin avisos nuevos y sin costo.

**Si de momento sigues en la 1.4.0:** en 4K, elige **Nativo (escena 1080p)** o cualquier modo de calidad del reescalado, y la línea no aparece.

## ⬆️ Actualizar

- **En Windows:** usa el botón de actualización del launcher, o descarga el zip de abajo y **extráelo sobre tu carpeta de OWL**. Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan.
- **Ninguna espera nueva por shaders, ni siquiera en el primer inicio después de la actualización.** El arreglo cambia un shader. OWL lo vuelve a preparar en la pantalla **Preparing shaders** que ya ves antes de que empiece el juego, así que el nivel carga igual de fluido que antes. **Medido (mi PC)**, la 1.4.1 iniciada con una caché de shaders de la 1.4.0: el shader se preparó en 0,01 s en esa pantalla, se precargaron los 18.910 pipelines, y durante el juego hubo 0 esperas por un shader y 0 dibujos saltados (la misma actualización sin este paso: 1 espera mientras cargaba el nivel). El segundo inicio, igual. Una instalación nueva prepara sus shaders exactamente igual que la 1.4.0.
- **¿Quieres volver a la 1.4.0?** Abre **Avanzado > Versión anterior**. OWL descarga `KillzoneShadowFall-OWL-1.4.0-windows.zip` (184,761,178 bytes) desde la release 1.4.0 y comprueba que es exactamente el archivo publicado antes de instalar nada.
- **En Linux:** ejecuta el `install.sh` del paquete nuevo. La versión anterior se guarda como `app.previous`, y `undo-update.sh` te lleva un paso atrás.

## 🚫 Sin probar

Nadie ha probado esto. Si lo haces tú, cuéntame cómo te fue.

- **Cualquier tarjeta gráfica AMD o Intel en Windows**, y tarjetas NVIDIA o Intel en Linux.
- **8K**: el launcher no tiene opción de 8K.
- **La Steam Deck**: nunca dibuja por encima de 1080p, así que este arreglo no hace nada ahí.
- **Cambiar el modo de calidad en el menú del juego mientras juegas** con este arreglo (Resolución completa necesita reiniciar de todos modos).
- **Volver de la 1.4.1 a la 1.4.0** con **Avanzado > Versión anterior**.
- **FSR 4 con los archivos de la descarga en una tarjeta AMD en Windows.** En el PC con Linux está medido; en Windows solo están comprobados los archivos y la fila **Instalados** del launcher.
- **El mensaje de FSR 4 en una tarjeta que no puede usar FSR 4** (necesita soporte INT8). El mensaje de archivos que faltan está comprobado en mi PC.

## ❤️ Gracias

- A **Lesca**, por el port de Killzone Shadow Fall para PC sobre el que está hecho OWL, al **equipo de shadPS4** por el núcleo de video, y a todos los que aparecen en las notas de la 1.4.0 y en el README.
- A **Claude** (Anthropic), a través de Claude Code, por código, arreglos y documentación bajo mi dirección.
- **A todos los que probaron, comentaron, compartieron un registro o simplemente dieron las gracias.**

Buena caza. 🦉
— Buser

---

### Archivos de terceros
El zip incluye en `bin` los archivos DLSS de NVIDIA (`nvngx_dlss.dll`, `nvngx_dlssg.dll`) y el archivo XeSS de Intel (`libxess.dll`), y en `fsr4_shaders` los archivos del modelo FSR 4 de AMD (licencia MIT).
Estas bibliotecas de reescalado son archivos de terceros aparte, con sus propias licencias; puedes borrarlas.
Las licencias de todos los archivos de terceros están en la carpeta `licenses`, con una lista en `licenses\THIRD-PARTY-NOTICES.md`.

### Descargas y análisis de virus
| Archivo | Para | Tamaño | SHA-256 |
|---|---|---|---|
| `KillzoneShadowFall-OWL-1.4.1-windows.zip` | Windows | 193.659.126 bytes | `0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541` |
| `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz` | Linux y Steam Deck (`install.sh`) | 120.001.020 bytes | `432d3d17b77cf2fcc17f3e9e598da35ae9f19a81fbb5ae98a64993a28ca933a4` |
| `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.AppImage` | RecompLauncher en Linux | 101.730.808 bytes | `e4c26a2ec4ed947e56209b3eb165618081ae6d1726e7a64d031c6a0bad212aa8` |
| `KillzoneShadowFall-Deck-1.4.1-deck.tar.gz` | carpeta para la Steam Deck (ejecuta `kzsf.sh`) | 88.810.461 bytes | `c6356c7626cd3e69aaedf66de80b95d570b22db5eaddc95e0853bdc0114c4e74` |

VirusTotal: [el zip de Windows, 0 de 51 motores lo marcaron](https://www.virustotal.com/gui/file/0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541). También analizados: [el AppImage, 0 de 53](https://www.virustotal.com/gui/file/e4c26a2ec4ed947e56209b3eb165618081ae6d1726e7a64d031c6a0bad212aa8), [el paquete de Linux, 0 de 54](https://www.virustotal.com/gui/file/432d3d17b77cf2fcc17f3e9e598da35ae9f19a81fbb5ae98a64993a28ca933a4) y [el archivo de la Steam Deck, 0 de 51](https://www.virustotal.com/gui/file/c6356c7626cd3e69aaedf66de80b95d570b22db5eaddc95e0853bdc0114c4e74).
