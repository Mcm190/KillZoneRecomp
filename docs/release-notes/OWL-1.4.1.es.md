> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall: la **versión de EE. UU. 01.81 (CUSA00190)** es la que uso para probar. Puedes probar con otras regiones, pero yo no puedo probarlas.
>
> OWL es software libre bajo la **GNU GPL v2 o posterior**, igual que el port de Lesca sobre el que está hecho. Todos los créditos originales se mantienen.

## OWL 1.4.1

**In English:** [release notes 1.4.1](https://github.com/buser2/killzone-shadowfall-owl/blob/main/docs/release-notes/OWL-1.4.1.md)

Hola, soy Buser. Una actualización pequeña de la 1.4.0 con un arreglo de imagen: en 4K con **Resolución completa (DLAA)**, en algunas salas faltaba una franja de luces. Arreglado.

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

**Medido (mi PC)**, la sala con niebla del capítulo 3 (sección 4) en 4K con DLAA: la línea desaparece, y la columna, los estantes y el holograma de abajo vuelven a estar iluminados. El costo es tan pequeño que no se puede medir (9–11 ms de tarjeta gráfica por fotograma, con y sin el arreglo). También comparé los capítulos 4, 8 y 9, la azotea del prólogo, y las imágenes a 1080p, 1440p, 1800p y ultrawide con y sin el arreglo: ningún otro cambio.

**Medido (PC con Linux)**, el mismo sitio en 4K con Resolución completa: la línea también desaparece, sin avisos nuevos y sin costo.

**Si de momento sigues en la 1.4.0:** en 4K, elige **Nativo (escena 1080p)** o cualquier modo de calidad del reescalado, y la línea no aparece.

## ⬆️ Actualizar

- **En Windows:** usa el botón de actualización del launcher, o descarga el zip de abajo y **extráelo sobre tu carpeta de OWL**. Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan.
- **El primer inicio después de la actualización puede tardar una fracción de segundo más mientras carga el nivel.** OWL vuelve a preparar una vez el único shader que cambió (**Medido**: 0,24 s en mi PC y 0,02 s en el PC con Linux, las dos veces detrás de la pantalla de carga). Los inicios siguientes no.
- **¿Quieres volver a la 1.4.0?** Abre **Avanzado > Versión anterior**. OWL descarga `KillzoneShadowFall-OWL-1.4.0-windows.zip` (184,761,178 bytes) desde la release 1.4.0 y comprueba que es exactamente el archivo publicado antes de instalar nada.
- **En Linux:** ejecuta el `install.sh` del paquete nuevo. La versión anterior se guarda como `app.previous`, y `undo-update.sh` te lleva un paso atrás.

## 🚫 Sin probar

Nadie ha probado esto. Si lo haces tú, cuéntame cómo te fue.

- **Cualquier tarjeta gráfica AMD o Intel en Windows**, y tarjetas NVIDIA o Intel en Linux.
- **8K**: el launcher no tiene opción de 8K.
- **La Steam Deck**: nunca dibuja por encima de 1080p, así que este arreglo no hace nada ahí.
- **Cambiar el modo de calidad en el menú del juego mientras juegas** con este arreglo (Resolución completa necesita reiniciar de todos modos).
- **Volver de la 1.4.1 a la 1.4.0** con **Avanzado > Versión anterior**.

## ❤️ Gracias

- A **Lesca**, por el port de Killzone Shadow Fall para PC sobre el que está hecho OWL, al **equipo de shadPS4** por el núcleo de video, y a todos los que aparecen en las notas de la 1.4.0 y en el README.
- A **Claude** (Anthropic), a través de Claude Code, por código, arreglos y documentación bajo mi dirección.
- **A todos los que probaron, comentaron, compartieron un registro o simplemente dieron las gracias.**

Buena caza. 🦉
— Buser

---

### Archivos de terceros
El zip incluye en `bin` los archivos DLSS de NVIDIA (`nvngx_dlss.dll`, `nvngx_dlssg.dll`) y el archivo XeSS de Intel (`libxess.dll`).
Estas bibliotecas de reescalado son archivos de terceros aparte, con sus propias licencias; puedes borrarlas.
Las licencias de todos los archivos de terceros están en la carpeta `licenses`, con una lista en `licenses\THIRD-PARTY-NOTICES.md`.

### Análisis de virus
<!-- Completar después de empaquetar: packaging/windows/release_check.sh muestra el tamaño y el SHA-256; pegar el enlace de VirusTotal. -->
El zip: `KillzoneShadowFall-OWL-1.4.1-windows.zip`, TAMAÑO bytes.
SHA-256 del zip: `SHA256`
VirusTotal: https://www.virustotal.com/gui/file/SHA256
