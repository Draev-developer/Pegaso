# Pegaso 0.9.2

Pegaso es el cliente P2P libre para Windows que descarga de las redes eMule (eD2K y Kad), de BitTorrent y de la web desde una sola lista. *English below.*

## Descarga

- **`Pegaso-0.9.2-setup.exe`** — instalador para Windows 10 y 11 de 64 bits. Se instala encima de versiones anteriores y conserva la configuración y las descargas. Incluye la extensión.
- **`Pegaso-0.9.2-extension-chromium.zip`** y **`Pegaso-0.9.2-extension-firefox.zip`** — la extensión sola (no cambia respecto a la 0.6).

## Qué cambia

- **El `.torrent` se quita solo.** Una vez la descarga está en la lista, el archivo `.torrent` que le pasaste ya no hace falta: Pegaso lo saca de la carpeta donde lo guardaste y lo manda a la papelera de reciclaje. Los torrents que creas tú no se tocan, y con `TorrentDeleteAdded=0` en `preferences.ini` se conservan todos.
- **Arranque mucho más corto con muchas descargas.** Cada torrent que ya estaba completo hacía que Pegaso repasara entero su lista de carpetas compartidas y volviera a marcar todos sus archivos. Un torrent que no ha bajado nada ya no pide nada, y los repasos que hacen falta se hacen una sola vez.
- **«Comprobando los archivos que tiene» sólo cuando se leen de verdad.** La mirada rápida a los datos de reanudación por la que pasan todos los torrentes al cargarse salía como si fuera la comprobación larga.
- **Un torrent completo se reconoce como completo al volver a abrir**, con lo que la protección que impide volver a bajar a escondidas lo que moviste funciona ya en todos los torrents y no sólo en algunos.
- **La actualización automática funciona en una instalación «para todos los usuarios».** Antes el instalador se negaba por falta de permisos y Pegaso ya se había cerrado; ahora pide permiso de administrador a Windows, y si no se lo das se queda como estaba y guarda lo descargado. Al terminar, el instalador vuelve a abrir Pegaso como tu usuario, sin permisos de administrador.

La lista completa está en [CHANGELOG.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.md).

---

## English

- **The `.torrent` takes itself away.** Once the download is in the list the `.torrent` file you handed over is not needed: Pegaso takes it out of the folder you saved it in and sends it to the recycle bin. Torrents you make yourself are not touched, and `TorrentDeleteAdded=0` in `preferences.ini` keeps them all.
- **A much shorter start with many downloads.** Every torrent which was already complete made Pegaso go over its whole list of shared folders and mark all of its files again. A torrent which has downloaded nothing now asks for nothing, and the passes which are needed are done once.
- **"Checking the files it has" only when they really are read.** The quick look at the resume data which every torrent goes through on being loaded showed up as though it were the long check.
- **A complete torrent is known to be complete when Pegaso opens again**, so the guard which keeps what you moved from being fetched again behind your back now works for every torrent and not only for some.
- **The automatic update works on an installation made for every user.** The installer used to refuse for want of rights, with Pegaso already closed; it now asks Windows for administrator rights, and if you do not give them Pegaso stays as it was and keeps what it downloaded. At the end the installer opens Pegaso again as you, without those rights.

The whole list is in [CHANGELOG.en.md](https://github.com/Draev-developer/Pegaso/blob/main/CHANGELOG.en.md).

## Licencia y créditos / License

GNU GPL v2. Pegaso deriva de eMule 0.72a (edición de la comunidad); el código fuente completo está en este repositorio. Pegaso derives from eMule 0.72a (community edition); the full source code is in this repository.
