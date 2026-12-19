# Pegaso 0.9

Pegaso es el cliente P2P libre para Windows que descarga de las redes eMule (eD2K y Kad), de BitTorrent y de la web desde una sola lista. *English below.*

## Descarga

- **`Pegaso-0.9-setup.exe`** — instalador para Windows 10 y 11 de 64 bits. No necesita permisos de administrador. Se instala encima de versiones anteriores y conserva la configuración y las descargas. Incluye la extensión.
- **`Pegaso-0.9-extension-chromium.zip`** y **`Pegaso-0.9-extension-firefox.zip`** — la extensión sola (no cambia respecto a la 0.6).

## Qué cambia

- **Buscar actualizaciones.** Herramientas → «Buscar actualizaciones»: Pegaso mira si hay una versión más nueva y, con tu permiso, descarga el instalador y se actualiza solo. Solo acepta el instalador publicado aquí, y comprueba su tamaño y su huella SHA-256 antes de instalarlo. Si prefieres que lo mire él de vez en cuando: Preferencias → General → «Buscar nuevas versiones cada X días» (viene apagado).
- **Registro de errores.** Todo error o aviso queda escrito con fecha y hora en `logs\Pegaso_Errors.log`, dentro de la carpeta de configuración; Herramientas → «Abrir el registro de errores» lo abre. Los mensajes que salen en una ventana quedan ahí también, así que ya no se pierden al aceptar.
- **Un torrent cuyos archivos han cambiado fuera de Pegaso ya no parece volver a descargarse.** Mientras BitTorrent los relee, la lista dice «Comprobando los archivos que tiene» en vez de empezar la barra de cero. Si algo falta de verdad, Pegaso pausa el torrent y lo explica, en lugar de bajar gigas a escondidas.
- **Mover un vídeo avisa al torrent** y comprueba que lo da por bueno; el archivo movido deja de figurar en Compartidos con su ruta antigua, y la carpeta de origen se deja en paz si aún tiene archivos del torrent.
- **Enlaces pegados: se dice qué pasa con cada línea.** Un enlace malo en medio ya no tira por la borda los de abajo; al terminar, Pegaso dice cuántos añadió y qué le pasa a cada uno de los demás, y los deja en el cuadro para arreglarlos.
- **Arranque más ligero tras un uso intenso** con muchos torrents grandes.

La lista completa está en [CHANGELOG.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.md).

---

## English

- **Looking for updates.** Tools → “Look for updates”: Pegaso sees whether there is a newer version and, with your leave, downloads the installer and updates itself. It accepts only the installer published here, and checks its size and its SHA-256 fingerprint before installing it. To have it look on its own now and then: Preferences → General → “Check for new version every X days” (it comes off).
- **An error log.** Every error and warning is written down, with the date and the time, in `logs\Pegaso_Errors.log` inside the settings folder; Tools → “Open the error log” opens it. The messages which come up in a box go there too, so they are no longer lost on OK.
- **A torrent whose files changed outside Pegaso no longer looks as though it were downloading again.** While BitTorrent reads them back, the list says “Checking the files it has” instead of starting the bar from zero. If something really is missing, Pegaso pauses the torrent and explains, instead of fetching gigabytes behind your back.
- **Moving a video tells the torrent** and makes sure it takes it; the moved file no longer stands in Shared files under its old path, and the folder it came from is left alone while it still holds the torrent's files.
- **Pasted links: what happens to each line is said.** A bad link in the middle no longer throws away the ones below it; at the end Pegaso says how many it added and what is wrong with each of the rest, and leaves them in the box to be mended.
- **A lighter start after heavy use** with many large torrents.

The whole list is in [CHANGELOG.en.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.en.md).

## Licencia y créditos / License

GNU GPL v2. Pegaso deriva de eMule 0.72a (edición de la comunidad); el código fuente completo está en este repositorio. Pegaso derives from eMule 0.72a (community edition); the full source code is in this repository.
