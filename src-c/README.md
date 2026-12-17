# Lefty — port a C (`src-c/`)

Greeter de Lane en C11 puro (decisión admin 2026-12-17). Habla el
protocolo JSON de greetd por su socket (`GREETD_SOCK`), sobre LaneTK-C.

- `lane/greetd`: cliente greetd (framing u32+JSON), parser tolerante,
  lineedit para usuario/clave.
- `lane/greeter`: UI Cairo/XCB sobre LaneTK (usuario, clave, estado,
  Tab/Enter/Esc), login completo create_session → password → start_session.
- `lefty` (binario): greeter real con xkbcommon.

## Verificación

    make -C src-c test    (greetd con servidor falso + UI bajo Xvfb)
