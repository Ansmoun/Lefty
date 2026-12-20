# Lefty

Greeter de Lane escrito en C11 y construido sobre **LaneTK-C**. Lefty se
integra con **greetd** y autenticación PAM; no necesita un runtime de
scripts ni una instalación de LaneTK en `/opt`.

## Cadena de arranque

    greetd
      │ ejecuta /etc/greetd/start-greeter.sh como el usuario del greeter
      ▼
    Xorg :N -noreset -auth ...
      │
      ▼
    /opt/lefty/bin/lefty --greeter
      │ create_session + respuestas PAM + start_session
      ▼
    greetd
      │ al terminar el greeter, cambia de usuario y ejecuta:
      ▼
    startx /opt/lane/bin/lane-session-c
      │ lee /tmp/lane-wm-choice y exporta LANE_WM
      ▼
    Lane C: autostart + laned + WM elegido

El cliente explícito de `startx` evita depender de `~/.xinitrc`. La
sesión C es la responsable de generar la configuración y arrancar los
componentes. El wrapper no cambia salidas, resoluciones ni monitores con
`xrandr`.

## Requisitos

- Linux, **greetd >= 0.10**, PAM configurado para greetd y Xorg.
- Un compilador C11, `make`, `pkg-config`, Pango/Cairo, XCB y
  xkbcommon para compilar.
- LaneTK-C en el árbol fuente; el instalador puede detectarlo como
  `../LaneTK/src-c`, `../lanetk/src-c` o mediante `LANETK_C_DIR`.
- Lane C instalado, con `/opt/lane/bin/lane-session-c` ejecutable.
- Herramientas X: `startx`, `xauth`, `xdpyinfo`, `xsetroot` y `xrdb`.
- El usuario configurado en greetd. En Void el paquete suele crear
  `_greeter`; el instalador conserva el usuario ya configurado o escoge
  `_greeter` como predeterminado.

## Instalación

Primero instala Lane C y comprueba que existe
`/opt/lane/bin/lane-session-c`. Desde este repositorio:

    export LANETK_C_DIR=/ruta/absoluta/LaneTK/src-c
    sudo env LANETK_C_DIR="$LANETK_C_DIR" tools/install.sh -y --install-deps

Sin `--install-deps`, el instalador indica qué dependencias faltan.
En Void los nombres de paquetes se resuelven contra `xbps`; en otros
sistemas hay que instalarlos con el gestor correspondiente.

El instalador:

1. Compila `src-c/build/lefty` antes de reemplazar la instalación.
2. Instala únicamente `/opt/lefty/bin/lefty` y el wrapper C.
3. Retira del prefijo `/opt/lefty` los archivos del runtime anterior.
4. Respalda `/etc/greetd/config.toml` y el wrapper existente con fecha.
5. Actualiza `[terminal]` y `[default_session]` sin perder otras secciones.
6. Instala el PAM de Void si falta, pero no pisa uno existente.
7. Comprueba sintaxis del wrapper, bibliotecas del binario y acceso del
   usuario del greeter.

No reinicia greetd ni apaga la sesión actual. Para aplicar la
configuración en Void:

    sudo sv restart greetd

o reinicia el equipo después de revisar el aviso de Xorg.

### Xorg.wrap

El instalador comprueba `/etc/X11/Xwrapper.config`, pero **no cambia una
política de seguridad automáticamente**. Si Xorg.wrap rechaza al usuario
del greeter, revisa `allowed_users` según la política de tu sistema; no
debes habilitar `anybody` sin entender las implicaciones.

## Configuración

`/etc/greetd/config.toml` queda con esta forma (el usuario puede ser el
que ya existía):

    [terminal]
    vt = "next"

    [default_session]
    command = "/etc/greetd/start-greeter.sh"
    user = "_greeter"

Variables útiles:

- `LEFTY_SESSION_CLIENT`: cliente pasado a `startx`; predeterminado
  `/opt/lane/bin/lane-session-c`.
- `LEFTY_LAYOUT`: `centered`, `win10`, `win8` o `gnome`; también se
  puede escribir en `/etc/greetd/lefty.conf`.
- `LEFTY_USER`, `LEFTY_MONITOR`, `LEFTY_SIZE`: usuario, salida RandR y
  tamaño para pruebas standalone.
- `LANETK_ICONS_DIR`: iconos PNG; el instalador usa
  `/opt/lefty/share/icons-png`.
- `LEFTY_GREETER_USER`: usuario de greetd al instalar.
- `LEFTY_BUILD_SANITIZERS=1`: compila el binario de instalación con
  ASan/UBSan; por defecto la instalación no los requiere.
- `DESTDIR` y `LEFTY_SKIP_DEPS=1`: prueban la instalación en un árbol
  temporal sin tocar el sistema.

## Protocolo y entrada

El socket usa framing `uint32` en orden nativo seguido de JSON. Tras la
autenticación se envía:

    {"type":"start_session","cmd":["startx","/opt/lane/bin/lane-session-c"]}

No se espera una respuesta a `start_session`: greetd continúa cuando el
greeter termina. El binario cierra el socket y sale; el wrapper detiene
Xorg para completar la transición. Antes de iniciar la sesión guarda el
ID elegido en `/tmp/lane-wm-choice`; Lane C lo persiste y lo aplica como
`LANE_WM` a `laned`.

La interfaz reproduce los layouts LuaJIT `centered`, `win10`, `win8` y
`gnome`: avatar, nombre, contraseña enmascarada con ojo, flecha de envío,
píldoras de sesión, reloj/fecha y controles de energía. Admite ratón,
foco por clic, cursor, selección, Ctrl+A, Enter, Escape, Backspace y
entrada UTF-8. En modo greeter la ventana usa la geometría de la salida
RandR superior (o `LEFTY_MONITOR`) y `override_redirect`, sin abarcar la
pantalla virtual. Después de un error de autenticación cierra la sesión
de greetd y reconecta en el siguiente intento.

## Verificación

    make -C src-c test LANETK_C_DIR=/ruta/absoluta/LaneTK/src-c
    ./tools/test-greeter.sh

Las pruebas cubren el protocolo con un greetd falso y la interfaz bajo
Xvfb. La validación final de VT, PAM y monitores debe hacerse en el
equipo real; una prueba en Xvfb no sustituye esa comprobación.

Las capturas de los cuatro layouts y las interacciones se prueban bajo
Xvfb; la validación final de VT, PAM y los monitores físicos sigue siendo
necesaria en el equipo real.
