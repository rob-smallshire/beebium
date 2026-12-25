# Wayland protocols

`keyboard-shortcuts-inhibit-unstable-v1.xml` is the protocol of that name
from wayland-protocols (`unstable/keyboard-shortcuts-inhibit/`), under its
own MIT licence, which the file carries; only its copyright sign is written
as "(C)". The build generates the client code from it with wayland-scanner
(libwayland-bin, which libwayland-dev brings), so the client needs no
wayland-protocols package. Used by src/app/WaylandShortcutInhibit.cpp (#377).
