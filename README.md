# Sonix_Argonaut

> **Firmware alternativo para el reproductor HiBy R1.**
> Un fork de [Sonix Player](https://github.com/Tartarus6/sonix-player) con la interfaz
> [SONIX ZERO](https://github.com/lumvek777/hiby-r1-custom) y un cliente **Subsonic/Navidrome** integrado.

> [!IMPORTANT]
> **Esto no es mío.** Es la obra de otras personas, y yo solo he ido añadiendo piezas encima.
> Los créditos están [más abajo](#créditos) y son la parte más importante de este documento.

> [!NOTE]
> Proyecto personal, hecho para aportar un poco a la comunidad y aprender en el proceso.
> Lo he hecho **usando IA**, aprendiendo del funcionamiento del sistema y cambiandos o ajustando piezas del mismo.
> Soy una persona curiosa con ganas de aprender, divertirse en el proceso y compartir lo que sale.

---

## Qué es

El **HiBy R1** es un reproductor de música portátil con un buen DAC (Cirrus Logic CS43131)
y un software que se le queda corto. **Sonix Player** lo sustituye por completo, escrito
sobre LVGL. Sobre esa base, **SONIX ZERO** le da una interfaz de matriz de puntos con un
carácter precioso. Y este fork añade, sobre todo, **Subsonic/Navidrome**: tu propia
música, servida desde tu propio servidor.

| | |
|---|---|
| **Pantalla** | 480×800, táctil |
| **Procesador** | Ingenic X1600 (MIPS) |
| **DAC** | Cirrus Logic CS43131 |
| **Sistema** | Linux embebido, interfaz en LVGL |
| **Licencia** | GPL-3.0 |

---

## Capturas

### Subsonic, con la misma estructura que la música local

La portada de Subsonic usa las **mismas tarjetas, los mismos iconos y las mismas
traducciones** que la sección de Música del sistema. Se leen como una sola cosa.

| | |
|---|---|
| ![Portada de Subsonic](screenshots/subsonic-home.png) | ![Todas las canciones](screenshots/subsonic-all-tracks.png) |
| **Portada** — las nueve secciones de Música y los extras | **Todas las canciones** — con insignias de calidad |
| ![Favoritos](screenshots/subsonic-favourites.png) | ![Años](screenshots/subsonic-years.png) |
| **Favoritos** — un solo título con tres pestañas | **Años** — el servidor no los da; se construyen |

### Lo demás

| | |
|---|---|
| ![Artistas del álbum](screenshots/subsonic-album-artists.png) | ![Reorganizar](screenshots/subsonic-rearrange.png) |
| **Artistas del álbum** — solo los que publican discos | **Reorganizar la portada** — arrastra y quita tarjetas |
| ![Tipografía](screenshots/fonts-accents.png) | |
| **Tipografía propia** — los acentos españoles salen bien | |

---

## Qué trae de más

### Subsonic / Navidrome
- **Las nueve secciones de Música**, con la misma estructura: Todas las canciones,
  Álbumes, Artistas, Artistas del álbum, Géneros, Años, Favoritos, Más reproducidos y Listas.
- **Buscar**, con las tres categorías: canciones, álbumes y artistas.
- **Listas de reproducción**: crear, borrar, añadir y quitar canciones.
- **Descargas** a la tarjeta, con cola y progreso, y **modo sin conexión**.
- **Biografías de artistas** y **letras**, si el servidor las tiene.
- **Escrobbling** (Last.fm / ListenBrainz) con interruptor.
- **Favoritos independientes**: lo que marcas en Subsonic va a tu servidor; lo que marcas
  en tu tarjeta va al sistema. Nunca se mezclan.
- **Insignias de calidad**: dorada para hi-res, verde para CD, como en el sistema.

### El sistema
- **La lupa de búsqueda** en todas las listas de la biblioteca.
- **El trinomio** de la sección de Música (reproducir + ordenar + buscar) en las listas de
  Subsonic también, con los iconos de puntos de ZERO.
- **Tipografía elegible**: mete tus `.ttf` en la carpeta `Fonts` de la tarjeta y cámbiala
  desde Ajustes → Apariencia → Fuente, sin reiniciar.
- **La portada de Subsonic se organiza** como la de Música: arrastra las tarjetas y quítalas.
- **Listas grandes sin límite**: se dibujan con 14 tarjetas recicladas, no una por canción.

### Lo que se arregló por el camino
- Los temporizadores despertaban el procesador ~90 veces más de lo necesario en reposo.
- Las listas de Subsonic se cortaban por abajo.
- El título de las listas se metía debajo de los botones.
- La estrella de reproducción escribía en los favoritos del sistema cuando no debía.
- El menú de tres puntos no hacía nada en las listas nuevas.

---

## Instalar

1. Descarga `r1.upt` de la [última release](https://github.com/Ares190/Sonix_Argonaut/releases/latest).
2. Comprueba el SHA-256 que aparece en la release.
3. **Batería por encima del 50 %.**
4. Copia `r1.upt` a la **raíz de la tarjeta microSD**.
5. En el reproductor: **Ajustes → Sistema → Actualizar firmware → Desde la tarjeta SD**.
6. No lo apagues ni saques la tarjeta hasta que termine.

**Solo para HiBy R1.** La imagen del R3 Pro II es otra y el actualizador no comprueba cuál le das.

---

## Créditos

Esto es lo más importante de todo el documento. **Nada de esto habría existido sin estas
personas y estos proyectos.**

### La base

| Proyecto | Quién | Qué aporta |
|---|---|---|
| [**Sonix Player**](https://github.com/Tartarus6/sonix-player) | **Tartarus6** | **Todo.** El reproductor completo: interfaz, audio, biblioteca, Wi-Fi, Bluetooth, radio, podcasts, audiolibros, el empaquetador de firmware y la documentación. Sin esto no hay nada. |
| [**Sonix (origen)**](https://github.com/Jepl4r/sonix-player) | **Jepl4r / M4ttia** | Quienes empezaron todo esto. El propio Sonix Player dice: *"Huge thanks for Jepl4r/M4ttia for being the one to start this project!"*. |
| [**SONIX ZERO**](https://github.com/lumvek777/hiby-r1-custom) | **lumvek777** | La interfaz: las tarjetas, los iconos dibujados con puntos, las tipografías, el diseño de cada pantalla. El carácter visual entero. |

### Sobre lo que se construyó

| Proyecto | Para qué |
|---|---|
| [**LVGL**](https://lvgl.io) | La librería de interfaz gráfica sobre la que está escrito todo |
| [**FreeType**](https://freetype.org) | El dibujo de las tipografías |
| [**Pixelarticons**](https://github.com/halfmage/pixelarticons) | Los iconos de la barra y el panel (batería, volumen, Wi-Fi, transporte, el corazón de favoritos), usados tal cual salen de su set bajo licencia MIT. La licencia y el crédito están en `LICENSE-pixelarticons` |
| [**Navidrome**](https://www.navidrome.org) | El servidor Subsonic con el que se integra (y su [API](https://www.navidrome.org/docs/developers/subsonic-api/), de la que aprendí cómo funciona) |
| [**HiBy**](https://hiby.com) | El hardware. Un aparato muy bien hecho |
| **Ingenic** y **Cirrus Logic** | El procesador X1600 y el DAC CS43131 |
| [**hiby-modding**](https://github.com/hiby-modding) y [**hiby_os_crack**](https://github.com/Tartarus6/hiby_os_crack) | El conocimiento sobre el formato de firmware y la partición del sistema, documentado para toda la comunidad |

### Tipografías

| Fuente | Autor | Licencia |
|---|---|---|
| **MiSans** (la que trae el sistema) | Xiaomi | — |
| [**Bitcount**](https://github.com/petrvanblokland/TYPETR-Bitcount) | **Petr van Blokland** / TYPETR | SIL OFL 1.1 |
| **Pixelify Sans** | — | SIL OFL 1.1 |
| **Inter** | **Rasmus Andersson** | SIL OFL 1.1 |
| **Noto Sans** y **IBM Plex Sans** | Google / IBM | SIL OFL 1.1 |

### Inspiración

El diseño de puntos de **SONIX ZERO** está inspirado en **Nothing**, la marca de teléfonos.
El propio nombre de la fuente que más le pega ("Nothing Font") lo dice claro.

### Gracias también

A toda la comunidad de [head-fi](https://www.head-fi.org), a la de [Reddit r/hiby](https://www.reddit.com/r/hiby/),
y a la gente que prueba, comenta y comparte. Un firmware sin nadie que lo pruebe no vale nada.

---

## Una nota honesta

Este proyecto existe porque un día quise que mi reproductor se viera mejor y encontre SONIX_ZERO y mostrara mi
música de otra manera. No soy ingeniero de audio ni de software: **soy una persona curiosa**,
con ganas de aprender, de hacerme preguntas, de equivocarme y de reírme en el camino.

**Lo he hecho con ayuda de IA**, sale de alguien haciendo preguntas,
leyendo lo que otros escribieron, probando cosas y compartiendo lo que funciona. La IA ha
sido una herramienta más, como el soldador o el editor de texto.

Lo que sí es mío es la intención: **esto es solo un proyecto para aportar algo a la comunidad.**
Si te sirve, úsalo. Si lo
mejoras, compártelo. Si encuentras un fallo, cuéntalo.

**Todo lo bueno de aquí es de quienes lo crearon primero.** Los errores, esos sí, son míos.

---

## Licencia

[GPL-3.0](LICENSE), como el proyecto del que viene. Cualquier derivado debe mantener la
misma licencia y los créditos de los autores originales.
