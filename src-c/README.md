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

Después de autenticar, `start_session` recibe un arreglo de argumentos:
`["startx", "/opt/lane/bin/lane-session-c"]`. `LEFTY_SESSION_CLIENT`
permite cambiar el cliente sin recompilar.

## Archivos

- `lib/greetd.c`: framing, JSON, sesiones y lineedit UTF-8.
- `lib/greeter.c`: ventana, dibujo offscreen y flujo PAM.
- `tools/lefty_main.c`: CLI, eventos XKB/XCB y reconexión.
- `tests/`: protocolo con socket falso y pruebas de UI.
