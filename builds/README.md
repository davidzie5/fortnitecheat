# Numbered builds

Every `build.ps1` run writes a new `fnware_vNNN.exe` here and keeps all older
binaries. The matching version string is compiled into the exe and reported to
the update authority.

To install the newest build locally, run `..\install_update.bat` — it waits for
the running `fnware.exe` to close, copies the highest-numbered build over it,
and relaunches.

To distribute: upload the chosen `fnware_vNNN.exe` through the dashboard's
**Update distribution** card, then press **Push to everyone**. Clients download
it, verify its SHA-256, and replace themselves automatically. **Retract** stops
the update being offered.
