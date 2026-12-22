# Pegaso 0.9.1

Pegaso es el cliente P2P libre para Windows que descarga de las redes eMule (eD2K y Kad), de BitTorrent y de la web desde una sola lista. *English below.*

## Descarga

- **`Pegaso-0.9.1-setup.exe`** — instalador para Windows 10 y 11 de 64 bits. No necesita permisos de administrador. Se instala encima de versiones anteriores y conserva la configuración y las descargas. Incluye la extensión.
- **`Pegaso-0.9.1-extension-chromium.zip`** y **`Pegaso-0.9.1-extension-firefox.zip`** — la extensión sola (no cambia respecto a la 0.6).

## Qué cambia

- **Archivos duplicados.** Herramientas → «Archivos duplicados…» enseña los archivos de las carpetas compartidas que tienen el mismo contenido, agrupados: en cada grupo, la copia que Pegaso ofrece y las que sobran, con su carpeta y su tamaño, y arriba cuánto espacio se libera si cada grupo se queda con una. Un botón marca todas las copias sobrantes, otro las borra —preguntando antes cuántas son y cuánto ocupan— y cada grupo conserva siempre al menos una. El nombre no cuenta: lo que se compara es el contenido, así que dos copias del mismo vídeo con nombres distintos salen juntas. Si borras la que Pegaso estaba ofreciendo, la que queda ocupa su sitio y el archivo se sigue compartiendo.
- **La conexión con el servidor deja de caerse cada hora y media.** eMule venía con el aviso de «sigo aquí» apagado y el servidor cerraba la conexión por silencio; ahora Pegaso lo manda cada 20 minutos.
- **Las carpetas compartidas no se recorren dos veces a la vez**, que era lo que dejaba recorridos a medias empezando de cero una y otra vez.
- **El registro de errores dice de dónde sale cada cuadro de error**: qué ventana, qué mensaje y qué orden de menú lo provocaron.

La lista completa está en [CHANGELOG.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.md).

---

## English

- **Duplicate files.** Tools → “Duplicate files…” shows the files of the shared folders which hold the same contents, grouped: in each group, the copy Pegaso offers and the ones over, with their folder and their size, and at the top how much space is freed if every group keeps one. One button marks every surplus copy, another deletes them — saying first how many they are and how much they take — and every group always keeps at least one. The name does not count: what is compared is the contents, so two copies of the same video under different names come out together. Delete the one Pegaso was offering and the one left takes its place, so the file goes on being shared.
- **The server connection stops dropping every hour and a half.** eMule came with the “still here” notice off and the server closed the connection for silence; Pegaso now sends it every 20 minutes.
- **The shared folders are not read twice at once**, which was what left passes half done and starting from zero over and over.
- **The error log says where each error box came from**: which window, which message and which menu command brought it up.

The whole list is in [CHANGELOG.en.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.en.md).

## Licencia y créditos / License

GNU GPL v2. Pegaso deriva de eMule 0.72a (edición de la comunidad); el código fuente completo está en este repositorio. Pegaso derives from eMule 0.72a (community edition); the full source code is in this repository.
