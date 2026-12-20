# Lefty C

Greeter C11 sobre LaneTK-C. El binario `src-c/build/lefty` habla el
protocolo greetd (`GREETD_SOCK`) y dibuja con Cairo/XCB.

## Compilar y probar

    make -C src-c test LANETK_C_DIR=/ruta/absoluta/LaneTK/src-c

`make test` usa ASan/UBSan de forma predeterminada y ejecuta la UI bajo
Xvfb cuando está disponible. Para una instalación de producción:

    make -B -C src-c build/lefty LANETK_C_DIR=/ruta/absoluta/LaneTK/src-c SAN=

## Modos

    lefty --greeter                 # requiere GREETD_SOCK
    lefty --standalone              # interfaz sin autenticación
    lefty --display=:99 --standalone
    lefty --session-client=/ruta/cliente --greeter
    lefty --standalone --layout=win10 --size=1024x600
    lefty --greeter --monitor=LVDS-1

Después de autenticar, `start_session` recibe un arreglo de argumentos:
`["startx", "/opt/lane/bin/lane-session-c"]`. `LEFTY_SESSION_CLIENT`
permite cambiar el cliente sin recompilar. La sesión elegida se guarda en
`/tmp/lane-wm-choice` y Lane C la aplica mediante `LANE_WM`.

## Archivos

- `lib/greetd.c`: framing, JSON, sesiones y lineedit UTF-8.
- `lib/greeter.c`: monitores RandR, layouts, widgets, ratón, dibujo
  offscreen y flujo PAM.
- `tools/lefty_main.c`: CLI, eventos XKB/XCB, temporizadores y reconexión.
- `tests/`: protocolo con socket falso, geometría y pruebas de UI.

Los layouts son `centered`, `win10`, `win8` y `gnome`. El instalador copia
los recursos PNG a `/opt/lefty/share/icons-png`; no instala Lua.
