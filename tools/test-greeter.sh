#!/bin/sh
# Prueba la interfaz C sin greetd ni una VT real.
#
#   ./tools/test-greeter.sh            modo standalone bajo Xephyr/Xvfb
#   ./tools/test-greeter.sh --greeter  requiere GREETD_SOCK y un servidor falso

set -eu
export PATH="/usr/sbin:/usr/bin:/sbin:/bin:$PATH"

LEFTY_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
LEFTY_BIN=${LEFTY_BIN:-$LEFTY_DIR/src-c/build/lefty}
if [ ! -x "$LEFTY_BIN" ] && [ -x "$LEFTY_DIR/bin/lefty" ]; then
    LEFTY_BIN=$LEFTY_DIR/bin/lefty
fi
if [ ! -x "$LEFTY_BIN" ]; then
    echo "test-greeter: compila src-c/build/lefty primero" >&2
    exit 1
fi

MODE=--standalone
if [ "$#" -gt 0 ]; then
    if [ "$#" -eq 1 ] && [ "$1" = "--greeter" ]; then
        MODE=--greeter
    else
        echo "Uso: $0 [--greeter]" >&2
        exit 2
    fi
fi
if [ "$MODE" = "--greeter" ] && [ -z "${GREETD_SOCK:-}" ]; then
    echo "test-greeter: --greeter necesita GREETD_SOCK" >&2
    exit 1
fi

SCREEN_W=${SCREEN_W:-1024}
SCREEN_H=${SCREEN_H:-600}
export XCURSOR_THEME=${XCURSOR_THEME:-Vimix-dark}
export XCURSOR_SIZE=${XCURSOR_SIZE:-24}

if command -v Xephyr >/dev/null 2>&1; then
    DISP=
    for d in 90 91 92 93 94 95 96 97 98 99; do
        if [ ! -e "/tmp/.X${d}-lock" ] && [ ! -S "/tmp/.X11-unix/X${d}" ]; then
            DISP=:$d
            break
        fi
    done
    [ -n "$DISP" ] || {
        echo "test-greeter: no hay displays libres" >&2
        exit 1
    }

    Xephyr "$DISP" -screen "${SCREEN_W}x${SCREEN_H}" -ac -br -noreset \
        -sw-cursor -title "lefty test ($DISP)" &
    XEPHYR_PID=$!
    cleanup() {
        kill "$XEPHYR_PID" 2>/dev/null || true
        wait "$XEPHYR_PID" 2>/dev/null || true
    }
    trap cleanup EXIT

    READY=0
    i=0
    while [ "$i" -lt 50 ]; do
        if DISPLAY="$DISP" xdpyinfo >/dev/null 2>&1; then
            READY=1
            break
        fi
        kill -0 "$XEPHYR_PID" 2>/dev/null || {
            echo "test-greeter: Xephyr murió" >&2
            exit 1
        }
        sleep 0.1
        i=$((i + 1))
    done
    [ "$READY" = "1" ] || {
        echo "test-greeter: Xephyr no respondió" >&2
        exit 1
    }
    xsetroot -cursor_name left_ptr >/dev/null 2>&1 || true
    echo "test-greeter: $LEFTY_BIN $MODE en $DISP"
    DISPLAY="$DISP" "$LEFTY_BIN" "$MODE"
elif command -v xvfb-run >/dev/null 2>&1; then
    echo "test-greeter: $LEFTY_BIN $MODE bajo Xvfb"
    xvfb-run -a -s "-screen 0 ${SCREEN_W}x${SCREEN_H}x24" "$LEFTY_BIN" "$MODE"
else
    echo "test-greeter: instala Xephyr o xvfb-run" >&2
    exit 1
fi
