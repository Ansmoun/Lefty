#!/bin/sh
# Wrapper de greetd para el binario C de Lefty.

# greetd hereda su socket del worker. Reabrir el script desde su camino
# permite cerrar esos fds en el propio wrapper, no solamente en los hijos.
if [ "${_LEFTY_WRAPPER_FDS_CLOSED:-0}" != "1" ]; then
    _LEFTY_WRAPPER_FDS_CLOSED=1
    export _LEFTY_WRAPPER_FDS_CLOSED
    exec sh -c '
        for f in /proc/self/fd/*; do
            [ -e "$f" ] || continue
            n=${f##*/}
            case "$n" in 0|1|2) continue ;; esac
            eval "exec $n<&-" 2>/dev/null || :
            eval "exec $n>&-" 2>/dev/null || :
        done
        exec sh "$@"
    ' sh "$0" "$@"
fi

export PATH="/usr/sbin:/usr/bin:/sbin:/bin:$PATH"

LOG=${LEFTY_LOG:-/var/log/lefty-greeter.log}
if [ -n "$LOG" ] && [ "$LOG" != "/dev/stderr" ]; then
    if : >>"$LOG" 2>/dev/null; then
        exec >>"$LOG" 2>&1
    else
        echo "start-greeter: no se puede abrir $LOG; uso stderr" >&2
    fi
fi

echo "=== lefty-greeter wrapper arrancando ==="
date
echo "USER=${USER:-} HOME=${HOME:-}"
echo "XDG_VTNR=${XDG_VTNR:-<unset>}"
echo "GREETD_SOCK=${GREETD_SOCK:-<unset>}"

LEFTY_DIR=${LEFTY_DIR:-/opt/lefty}
LEFTY_BIN=${LEFTY_BIN:-$LEFTY_DIR/bin/lefty}
if [ ! -x "$LEFTY_BIN" ] && [ -x "$LEFTY_DIR/src-c/build/lefty" ]; then
    LEFTY_BIN=$LEFTY_DIR/src-c/build/lefty
fi
if [ ! -x "$LEFTY_BIN" ]; then
    echo "start-greeter: no existe el binario C $LEFTY_BIN" >&2
    exit 1
fi

if [ -d "$LEFTY_DIR/share/icons-png" ]; then
    LANETK_ICONS_DIR=${LANETK_ICONS_DIR:-$LEFTY_DIR/share/icons-png}
    export LANETK_ICONS_DIR
fi

LEFTY_SESSION_CLIENT=${LEFTY_SESSION_CLIENT:-/opt/lane/bin/lane-session-c}
export LEFTY_SESSION_CLIENT
case "$LEFTY_SESSION_CLIENT" in
    */*) [ -x "$LEFTY_SESSION_CLIENT" ] || {
        echo "start-greeter: falta el cliente de sesión $LEFTY_SESSION_CLIENT" >&2
        exit 1
    } ;;
    *) command -v "$LEFTY_SESSION_CLIENT" >/dev/null 2>&1 || {
        echo "start-greeter: no se encuentra $LEFTY_SESSION_CLIENT" >&2
        exit 1
    } ;;
esac

TEST_MODE=0
[ "${1:-}" = "--test" ] && TEST_MODE=1

if [ "$TEST_MODE" = "1" ]; then
    VT=${XDG_VTNR:-7}
    DISPLAY_NUM=${LEFTY_DISPLAY:-99}
else
    VT=${XDG_VTNR:-7}
    DISPLAY_NUM=${LEFTY_DISPLAY:-}
    if [ -z "$DISPLAY_NUM" ]; then
        for d in 0 1 2 3 4 5 6 7 8 9; do
            if [ ! -e "/tmp/.X${d}-lock" ] && [ ! -S "/tmp/.X11-unix/X${d}" ]; then
                DISPLAY_NUM=$d
                break
            fi
        done
    fi
    [ -z "$DISPLAY_NUM" ] && DISPLAY_NUM=0
fi

echo "start-greeter: display=:$DISPLAY_NUM vt=$VT"

HOME=${HOME:-/tmp}
XAUTH=${LEFTY_XAUTH:-$HOME/.Xauthority}
if ! mkdir -p "$(dirname "$XAUTH")" 2>/dev/null || ! touch "$XAUTH"; then
    echo "start-greeter: no se puede preparar $XAUTH" >&2
    exit 1
fi
chmod 600 "$XAUTH"
export XAUTHORITY="$XAUTH"
export DISPLAY=":$DISPLAY_NUM"

if command -v mcookie >/dev/null 2>&1; then
    COOKIE=$(mcookie 2>/dev/null)
else
    COOKIE=$(od -An -N16 -tx1 /dev/urandom 2>/dev/null | tr -d '[:space:]')
fi
if [ "${#COOKIE}" -ne 32 ]; then
    echo "start-greeter: no se pudo generar la cookie X" >&2
    exit 1
fi
xauth -f "$XAUTH" remove ":$DISPLAY_NUM" >/dev/null 2>&1 || :
if ! xauth -f "$XAUTH" add ":$DISPLAY_NUM" MIT-MAGIC-COOKIE-1 "$COOKIE"; then
    echo "start-greeter: xauth no pudo registrar la cookie" >&2
    exit 1
fi

LEFTY_PID=
XORG_PID=
stop_pid() {
    pid=$1
    [ -n "$pid" ] || return 0
    kill -TERM "$pid" 2>/dev/null || :
    i=0
    while [ "$i" -lt 20 ]; do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.05
        i=$((i + 1))
    done
    kill -KILL "$pid" 2>/dev/null || :
    wait "$pid" 2>/dev/null || :
}
cleanup() {
    stop_pid "$LEFTY_PID"
    stop_pid "$XORG_PID"
}
trap cleanup EXIT
trap 'exit 1' TERM INT HUP

XORG_BIN=${XORG_BIN:-Xorg}
(
    for f in /proc/self/fd/*; do
        [ -e "$f" ] || continue
        n=${f##*/}
        case "$n" in 0|1|2) continue ;; esac
        eval "exec $n<&-" 2>/dev/null || :
        eval "exec $n>&-" 2>/dev/null || :
    done
    exec "$XORG_BIN" ":$DISPLAY_NUM" -seat seat0 -nolisten tcp -noreset \
        -auth "$XAUTH" "vt$VT"
) &
XORG_PID=$!

READY=0
i=0
while [ "$i" -lt 50 ]; do
    if xdpyinfo >/dev/null 2>&1; then
        READY=1
        break
    fi
    if ! kill -0 "$XORG_PID" 2>/dev/null; then
        echo "start-greeter: Xorg murió durante el arranque" >&2
        exit 1
    fi
    sleep 0.1
    i=$((i + 1))
done
if [ "$READY" != "1" ]; then
    echo "start-greeter: Xorg no respondió en 5s" >&2
    exit 1
fi

echo "start-greeter: Xorg listo (pid=$XORG_PID)"
export XCURSOR_THEME=${XCURSOR_THEME:-Vimix-dark}
export XCURSOR_SIZE=${XCURSOR_SIZE:-24}
if [ -f "$HOME/.Xresources" ]; then
    xrdb -merge "$HOME/.Xresources" >/dev/null 2>&1 || :
fi
xsetroot -cursor_name left_ptr >/dev/null 2>&1 || :

# El shell interior cierra los fds heredados sin leer el script desde ellos.
sh -c '
    for f in /proc/self/fd/*; do
        [ -e "$f" ] || continue
        n=${f##*/}
        case "$n" in 0|1|2) continue ;; esac
        eval "exec $n<&-" 2>/dev/null || :
        eval "exec $n>&-" 2>/dev/null || :
    done
    exec "$@"
' sh "$LEFTY_BIN" --greeter &
LEFTY_PID=$!
echo "[$(date +%T)] lefty lanzado (pid=$LEFTY_PID)"

wait "$LEFTY_PID"
EXIT_CODE=$?
LEFTY_PID=
echo "[$(date +%T)] lefty salió con $EXIT_CODE"
exit "$EXIT_CODE"
