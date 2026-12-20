#!/bin/sh
# Instala Lefty C y deja greetd listo para reiniciar.
#
# Uso:
#   sudo tools/install.sh [-y] [--install-deps]
#   DESTDIR=/ruta/temporal tools/install.sh -y --skip-deps
#
# -y, --yes          no pedir confirmación
#     --install-deps instalar paquetes faltantes en Void Linux
#     --skip-deps    no comprobar dependencias (útil para DESTDIR)

set -eu

AUTO_YES=0
INSTALL_DEPS=0
SKIP_DEPS=${LEFTY_SKIP_DEPS:-0}
while [ "$#" -gt 0 ]; do
    case "$1" in
        -y|--yes) AUTO_YES=1 ;;
        --install-deps) INSTALL_DEPS=1 ;;
        --skip-deps) SKIP_DEPS=1 ;;
        -h|--help) sed -n '2,10p' "$0"; exit 0 ;;
        *) echo "Argumento desconocido: $1" >&2; exit 2 ;;
    esac
    shift
done

DESTDIR=${DESTDIR:-}
case "$DESTDIR" in
    /) DESTDIR= ;;
    */) DESTDIR=${DESTDIR%/} ;;
esac
if [ -n "$DESTDIR" ]; then
    case "$DESTDIR" in
        /*) ;;
        *) echo "install.sh: DESTDIR debe ser una ruta absoluta" >&2; exit 1 ;;
    esac
fi

SELF_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SRC=${LEFTY_SRC:-$(CDPATH= cd -- "$SELF_DIR/.." && pwd)}
case "$SRC" in
    /*) ;;
    *) SRC=$(CDPATH= cd -- "$SRC" && pwd) ;;
esac
DST="$DESTDIR/opt/lefty"
GREETD_DIR="$DESTDIR/etc/greetd"
CONFIG="$GREETD_DIR/config.toml"
WRAPPER="$GREETD_DIR/start-greeter.sh"
PAM_FILE="$DESTDIR/etc/pam.d/greetd"
XWRAPPER="$DESTDIR/etc/X11/Xwrapper.config"
LOG_FILE="$DESTDIR/var/log/lefty-greeter.log"

if [ "$(id -u)" -ne 0 ] && [ -z "$DESTDIR" ]; then
    echo "install.sh: necesita root; usa sudo o DESTDIR para una prueba" >&2
    exit 1
fi
if [ ! -f "$SRC/src-c/tools/lefty_main.c" ]; then
    echo "install.sh: no encuentra el port C en $SRC/src-c" >&2
    exit 1
fi
if [ "$DST" = "$SRC" ] || [ -L "$DST" ]; then
    echo "install.sh: origen/destino inválido o destino con enlace simbólico" >&2
    exit 1
fi

LANETK_C_DIR=${LANETK_C_DIR:-}
if [ -z "$LANETK_C_DIR" ]; then
    for candidate in \
        "$SRC/../LaneTK/src-c" \
        "$SRC/../lanetk/src-c" \
        "$SRC/../github__Ansmoun__LaneTK/src-c" \
        "$SRC/LaneTK/src-c" \
        "$SRC/lanetk/src-c"
    do
        if [ -f "$candidate/lib/draw.c" ]; then
            LANETK_C_DIR=$candidate
            break
        fi
    done
fi
case "$LANETK_C_DIR" in
    /*) ;;
    *) LANETK_C_DIR=$(CDPATH= cd -- "$LANETK_C_DIR" 2>/dev/null && pwd) || LANETK_C_DIR= ;;
esac
if [ -z "$LANETK_C_DIR" ] || [ ! -f "$LANETK_C_DIR/lib/draw.c" ]; then
    echo "install.sh: LANETK_C_DIR debe apuntar a LaneTK/src-c" >&2
    echo "            export LANETK_C_DIR=/ruta/absoluta/LaneTK/src-c" >&2
    exit 1
fi

is_void() {
    if [ -n "${LEFTY_OS:-}" ]; then
        [ "$LEFTY_OS" = "void" ]
        return
    fi
    if [ -n "$DESTDIR" ] && [ -f "$DESTDIR/etc/os-release" ]; then
        grep -q '^ID="\?void"\?$' "$DESTDIR/etc/os-release"
    else
        grep -q '^ID="\?void"\?$' /etc/os-release 2>/dev/null
    fi
}
has_cmd() { command -v "$1" >/dev/null 2>&1; }
confirm() {
    [ "$AUTO_YES" = "1" ] && return 0
    printf '==> %s [y/N] ' "$1"
    answer=
    read -r answer
    case "$answer" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

MISSING_CMDS=
MISSING_PKGS=
need_cmd() {
    has_cmd "$1" || MISSING_CMDS="$MISSING_CMDS $1"
}
need_pkg() {
    if ! has_cmd pkg-config || ! pkg-config --exists "$1"; then
        MISSING_PKGS="$MISSING_PKGS $1"
    fi
}
check_deps() {
    MISSING_CMDS=
    MISSING_PKGS=
    need_cmd cc
    need_cmd make
    need_cmd pkg-config
    need_pkg pangocairo
    need_pkg xcb
    need_pkg xkbcommon
    need_cmd greetd
    if ! has_cmd Xorg && ! has_cmd Xorg.wrap; then
        MISSING_CMDS="$MISSING_CMDS Xorg"
    fi
    need_cmd startx
    need_cmd xauth
    need_cmd xdpyinfo
    need_cmd xsetroot
    need_cmd xrdb
    need_cmd loginctl
}

if [ "$SKIP_DEPS" != "1" ]; then
    echo "==> Verificando dependencias de compilación y ejecución"
    check_deps
    if [ -n "$MISSING_CMDS$MISSING_PKGS" ]; then
        echo "    Faltan:$MISSING_CMDS $MISSING_PKGS"
        if [ "$INSTALL_DEPS" = "1" ] && is_void && [ -z "$DESTDIR" ] && [ "$(id -u)" -eq 0 ]; then
            PACKAGES=
            add_package() {
                case " $PACKAGES " in
                    *" $1 "*) ;;
                    *) PACKAGES="$PACKAGES $1" ;;
                esac
            }
            for item in $MISSING_CMDS $MISSING_PKGS; do
                case "$item" in
                    cc|make|pkg-config) add_package base-devel; add_package pkg-config ;;
                    pangocairo) add_package pango-devel; add_package cairo-devel ;;
                    xcb) add_package libxcb-devel ;;
                    xkbcommon) add_package libxkbcommon-devel ;;
                    greetd) add_package greetd ;;
                    Xorg|Xorg.wrap) add_package xorg-minimal ;;
                    startx) add_package xinit ;;
                    xauth|xdpyinfo|xsetroot|xrdb) add_package "$item" ;;
                    loginctl) add_package elogind ;;
                    *) echo "No hay equivalencia Void para $item" >&2; exit 1 ;;
                esac
            done
            echo "==> Instalando:$PACKAGES"
            confirm "¿Instalar los paquetes faltantes?" || exit 1
            # PACKAGES contiene únicamente nombres de paquetes Void.
            # shellcheck disable=SC2086
            xbps-install -Sy $PACKAGES
            check_deps
            if [ -n "$MISSING_CMDS$MISSING_PKGS" ]; then
                echo "install.sh: todavía faltan:$MISSING_CMDS $MISSING_PKGS" >&2
                exit 1
            fi
        else
            echo "    En Void: xbps-install -Sy base-devel pkg-config pango-devel cairo-devel libxcb-devel libxkbcommon-devel greetd xorg-minimal xinit xauth xdpyinfo xsetroot xrdb elogind" >&2
            echo "    O ejecuta de nuevo con --install-deps." >&2
            exit 1
        fi
    else
        echo "    OK      dependencias presentes"
    fi
else
    echo "==> Dependencias omitidas (--skip-deps)"
fi

echo "==> Compilando Lefty C con LaneTK-C"
if [ "${LEFTY_BUILD_SANITIZERS:-0}" = "1" ]; then
    make -B -C "$SRC/src-c" build/lefty LANETK_C_DIR="$LANETK_C_DIR"
else
    make -B -C "$SRC/src-c" build/lefty LANETK_C_DIR="$LANETK_C_DIR" SAN=
fi
[ -x "$SRC/src-c/build/lefty" ] || {
    echo "install.sh: la compilación no produjo src-c/build/lefty" >&2
    exit 1
}

SESSION_CLIENT=${LEFTY_SESSION_CLIENT:-/opt/lane/bin/lane-session-c}
if [ -z "$DESTDIR" ]; then
    case "$SESSION_CLIENT" in
        */*) [ -x "$SESSION_CLIENT" ] || {
            echo "install.sh: falta el cliente C de Lane: $SESSION_CLIENT" >&2
            echo "            Instala Lane C o define LEFTY_SESSION_CLIENT." >&2
            exit 1
        } ;;
        *) command -v "$SESSION_CLIENT" >/dev/null 2>&1 || {
            echo "install.sh: no se encuentra el cliente C de Lane: $SESSION_CLIENT" >&2
            exit 1
        } ;;
    esac
fi

existing_user=
if [ -f "$CONFIG" ]; then
    existing_user=$(awk -F'"' '
        /^[ \t]*\[/ { in_default = ($0 ~ /\[default_session\][ \t]*(#.*)?$/) }
        in_default && /^[ \t]*user[ \t]*=/ { print $2; exit }
    ' "$CONFIG")
fi
GREETER_USER=${LEFTY_GREETER_USER:-}
if [ -z "$GREETER_USER" ]; then
    if [ -n "$existing_user" ] && id "$existing_user" >/dev/null 2>&1; then
        GREETER_USER=$existing_user
    elif is_void && id _greeter >/dev/null 2>&1; then
        GREETER_USER=_greeter
    elif id greeter >/dev/null 2>&1; then
        GREETER_USER=greeter
    elif is_void; then
        GREETER_USER=_greeter
    else
        GREETER_USER=greeter
    fi
fi
case "$GREETER_USER" in
    ''|*[!A-Za-z0-9_.-]*)
        echo "install.sh: usuario de greetd inválido: $GREETER_USER" >&2
        exit 1
        ;;
esac
GREETER_COMMAND=${LEFTY_GREETER_COMMAND:-/etc/greetd/start-greeter.sh}
case "$GREETER_COMMAND" in
    *\"*) echo "install.sh: command de greetd contiene comillas" >&2; exit 1 ;;
    /*) ;;
    *) echo "install.sh: command de greetd debe ser una ruta absoluta" >&2; exit 1 ;;
esac
if [ "$GREETER_COMMAND" != "/etc/greetd/start-greeter.sh" ]; then
    WRAPPER="$DESTDIR$GREETER_COMMAND"
fi

if ! id "$GREETER_USER" >/dev/null 2>&1; then
    if [ -n "$DESTDIR" ]; then
        echo "    AVISO   usuario $GREETER_USER no existe en el sistema de pruebas"
    else
        echo "==> Creando usuario del greeter: $GREETER_USER"
        GREETER_HOME=/var/lib/$GREETER_USER
        [ "$GREETER_USER" = "greeter" ] && GREETER_HOME=/home/.greeter
        NOLOGIN=$(command -v nologin || true)
        [ -n "$NOLOGIN" ] || NOLOGIN=/usr/sbin/nologin
        useradd -r -M -d "$GREETER_HOME" -s "$NOLOGIN" "$GREETER_USER"
        mkdir -p "$GREETER_HOME"
        chown "$GREETER_USER":"$(id -gn "$GREETER_USER")" "$GREETER_HOME"
        if getent group video >/dev/null 2>&1; then
            usermod -a -G video "$GREETER_USER"
        fi
    fi
else
    echo "    OK      usuario greetd: $GREETER_USER"
fi

if [ ! -f "$PAM_FILE" ]; then
    if is_void; then
        install -d -m 755 "$(dirname "$PAM_FILE")"
        install -m 644 "$SRC/tools/greetd.pam" "$PAM_FILE"
        echo "    OK      PAM de greetd instalado"
    else
        echo "    AVISO   falta $PAM_FILE; greetd necesita PAM" >&2
    fi
else
    echo "    OK      PAM de greetd presente"
fi

if [ -f "$XWRAPPER" ]; then
    if grep -Eq '^[ \t]*allowed_users[ \t]*=[ \t]*anybody' "$XWRAPPER"; then
        echo "    OK      Xorg permite el usuario del greeter"
    else
        echo "    AVISO   Xwrapper.config no tiene allowed_users = anybody"
        echo "            No lo modifiqué; si Xorg.wrap rechaza al greeter, revisa esa política."
    fi
else
    echo "    AVISO   falta $XWRAPPER; verifica los permisos de Xorg.wrap"
fi

install -d -m 755 "$GREETD_DIR" "$(dirname "$WRAPPER")"
STAMP=$(date +%Y%m%d-%H%M%S)
if [ -f "$CONFIG" ]; then
    cp -p "$CONFIG" "$CONFIG.bak.$STAMP"
    echo "    OK      respaldo $CONFIG.bak.$STAMP"
fi
if [ -f "$WRAPPER" ]; then
    cp -p "$WRAPPER" "$WRAPPER.bak.$STAMP"
fi

TMP_CONFIG="$GREETD_DIR/.config.toml.lefty.$$"
trap 'rm -f "$TMP_CONFIG"' EXIT
if [ -f "$CONFIG" ]; then
    awk -v command="$GREETER_COMMAND" -v user="$GREETER_USER" '
        function close_section() {
            if (section == "terminal" && !vt_seen) print "vt = \"next\"";
            if (section == "default") {
                if (!command_seen) print "command = \"" command "\"";
                if (!user_seen) print "user = \"" user "\"";
            }
        }
        BEGIN { section = "other" }
        /^[ \t]*\[/ {
            close_section();
            if ($0 ~ /^[ \t]*\[terminal\][ \t]*(#.*)?$/) {
                section = "terminal"; terminal_seen = 1;
            } else if ($0 ~ /^[ \t]*\[default_session\][ \t]*(#.*)?$/) {
                section = "default"; default_seen = 1;
            } else {
                section = "other";
            }
            print;
            next;
        }
        section == "terminal" && /^[ \t]*vt[ \t]*=/ {
            if (!vt_seen) print "vt = \"next\"";
            vt_seen = 1;
            next;
        }
        section == "default" && /^[ \t]*command[ \t]*=/ {
            if (!command_seen) print "command = \"" command "\"";
            command_seen = 1;
            next;
        }
        section == "default" && /^[ \t]*user[ \t]*=/ {
            if (!user_seen) print "user = \"" user "\"";
            user_seen = 1;
            next;
        }
        { print }
        END {
            close_section();
            if (!terminal_seen) {
                print ""; print "[terminal]"; print "vt = \"next\"";
            }
            if (!default_seen) {
                print ""; print "[default_session]";
                print "command = \"" command "\"";
                print "user = \"" user "\"";
            }
        }
    ' "$CONFIG" > "$TMP_CONFIG"
else
    cat > "$TMP_CONFIG" <<EOF
[terminal]
vt = "next"

[default_session]
command = "$GREETER_COMMAND"
user = "$GREETER_USER"
EOF
fi
install -d -m 755 "$DST/bin"
install -m 755 "$SRC/src-c/build/lefty" "$DST/bin/lefty.new"
LANETK_ROOT=$(CDPATH= cd -- "$LANETK_C_DIR/.." && pwd)
if [ -d "$LANETK_ROOT/icons-png" ]; then
    install -d -m 755 "$DST/share/icons-png"
    cp -R "$LANETK_ROOT/icons-png/." "$DST/share/icons-png/"
    echo "    OK      iconos en $DST/share/icons-png"
else
    echo "    AVISO   no hay iconos PNG en $LANETK_ROOT/icons-png"
fi

# Retira del prefijo instalado los archivos del runtime anterior.
rm -rf "$DST/src" "$DST/src-c" "$DST/tests" "$DST/tools" "$DST/docs"
rm -f "$DST/run" "$DST/config.conf" "$DST/README.md"
mv -f "$DST/bin/lefty.new" "$DST/bin/lefty"
install -m 755 "$SRC/tools/start-greeter.sh" "$WRAPPER"

install -d -m 755 "$DESTDIR/var/lib/lefty" "$(dirname "$LOG_FILE")"
if [ -z "$DESTDIR" ] && id "$GREETER_USER" >/dev/null 2>&1; then
    chown "$GREETER_USER":"$(id -gn "$GREETER_USER")" "$DESTDIR/var/lib/lefty"
fi
touch "$LOG_FILE"
if [ -z "$DESTDIR" ]; then
    chown "$GREETER_USER":"$(id -gn "$GREETER_USER")" "$LOG_FILE"
    chmod 640 "$LOG_FILE"
else
    chmod 644 "$LOG_FILE"
fi

sh -n "$WRAPPER"
if command -v ldd >/dev/null 2>&1; then
    MISSING_LIBS=$(ldd "$DST/bin/lefty" 2>/dev/null | grep 'not found' || true)
    if [ -n "$MISSING_LIBS" ]; then
        echo "install.sh: bibliotecas faltantes:$MISSING_LIBS" >&2
        exit 1
    fi
fi
if [ -z "$DESTDIR" ] && id "$GREETER_USER" >/dev/null 2>&1; then
    if command -v runuser >/dev/null 2>&1; then
        runuser -u "$GREETER_USER" -- "$DST/bin/lefty" --help >/dev/null
    elif command -v sudo >/dev/null 2>&1; then
        sudo -u "$GREETER_USER" "$DST/bin/lefty" --help >/dev/null
    fi
fi

mv -f "$TMP_CONFIG" "$CONFIG"
chmod 644 "$CONFIG"

echo
echo "==> Lefty C instalado en $DST/bin/lefty"
echo "    greetd configurado en $CONFIG"
echo "    No reinicié greetd ni apagué la sesión actual."
if [ -z "$DESTDIR" ] && is_void; then
    echo "    Para aplicarlo: sudo sv restart greetd"
else
    echo "    Reinicia el equipo o recarga greetd cuando termines las pruebas."
fi
