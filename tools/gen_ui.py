"""Genera src/EspejoUi.h: código ActionScript 2 (bytecode de DoAction) que se añade a inventory.gfx al cargarse.

Crea, con las piezas del propio inventario (ContainerEntryText para los textos) y formas dibujadas:
  _root.Espejo_btn    botón "Customize [Z]" sobre el muñeco
  _root.Espejo_panel  panel sobre la página derecha: título, 6 pestañas, 12 filas (nombre, <, barra, >, valor)
                      y los botones Apply / Discard / Zoom
Cada clic manda un FSCommand que atiende el plugin (Espejo_*). La barra manda "fila:x" con la x del ratón.

Patrón de construcción adaptado de tools/gen_ui_actions.py de DAOTransmog (MIT, Co0lDoge).
Uso: py tools/gen_ui.py  (escribe src/EspejoUi.h)
"""
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'src', 'EspejoUi.h')

ROWS = 12
ROW_Y0, ROW_H = 56.0, 28.0
BAR_X, BAR_W, BAR_H = 138.0, 140.0, 12.0
PANEL_X, PANEL_Y, PANEL_W, PANEL_H = 548.0, 166.0, 350.0, 436.0
BTN_X, BTN_Y, BTN_W, BTN_H = 286.0, 146.0, 104.0, 21.0
TABS = ['Head', 'Eyes', 'Nose', 'Mouth', 'Jaw', 'Other']

constants, cp_map = [], {}


def cp(s):
    if s not in cp_map:
        cp_map[s] = len(constants)
        constants.append(s)
    return cp_map[s]


def push_cp(s):
    i = cp(s)
    if i < 256:
        return b'\x96' + struct.pack('<H', 2) + b'\x08' + struct.pack('<B', i)
    return b'\x96' + struct.pack('<H', 3) + b'\x09' + struct.pack('<H', i)


def push_i(v):
    return b'\x96' + struct.pack('<H', 5) + b'\x07' + struct.pack('<i', int(v))


def push_d(v):
    raw = struct.pack('<d', float(v))  # SWF: las dos mitades del double intercambiadas
    return b'\x96' + struct.pack('<H', 9) + b'\x06' + raw[4:8] + raw[0:4]


CALL_METHOD_POP = b'\x52\x17'
SET_MEMBER = b'\x4f'
GET_MEMBER = b'\x4e'
GET_VARIABLE = b'\x1c'
ADD2 = b'\x47'
RETURN = b'\x3e'


def define_func(body):
    return b'\x9b\x05\x00\x00\x00\x00' + struct.pack('<H', len(body)) + body


def path(parts):
    code = push_cp('_root') + GET_VARIABLE
    for p in parts:
        code += push_cp(p) + GET_MEMBER
    return code


def set_d(obj, prop, v):
    return obj + push_cp(prop) + push_d(v) + SET_MEMBER


def set_i(obj, prop, v):
    return obj + push_cp(prop) + push_i(v) + SET_MEMBER


def set_s(obj, prop, v):
    return obj + push_cp(prop) + push_cp(v) + SET_MEMBER


def call(obj, method, *args_code):
    code = b''
    for a in reversed(args_code):
        code += a
    return code + push_i(len(args_code)) + obj + push_cp(method) + CALL_METHOD_POP


def draw_box(obj, w, h, fill, alpha, border=None, bw=1.0, x=0.0, y=0.0):
    code = call(obj, 'lineStyle', push_d(bw), push_i(border), push_d(100.0)) if border is not None \
        else call(obj, 'lineStyle', push_i(0))
    code += call(obj, 'beginFill', push_i(fill), push_d(alpha))
    code += call(obj, 'moveTo', push_d(x), push_d(y))
    for px, py in [(x + w, y), (x + w, y + h), (x, y + h), (x, y)]:
        code += call(obj, 'lineTo', push_d(px), push_d(py))
    code += call(obj, 'endFill')
    return code


def new_clip(parent, name, depth):
    return call(path(parent), 'createEmptyMovieClip', push_cp(name), push_i(depth))


def label(parts, name, depth, x, y, w, text):
    """ContainerEntryText del inventario (un clip con TextField dentro), sin ratón."""
    me = path(parts + [name])
    tf = path(parts + [name, 'TextField'])
    code = call(path(parts), 'attachMovie', push_cp('ContainerEntryText'), push_cp(name), push_i(depth))
    code += set_d(me, '_x', x) + set_d(me, '_y', y)
    code += set_d(tf, '_width', w) + set_s(tf, 'text', text)
    code += set_i(me, 'mouseChildren', 0) + set_i(me, 'mouseEnabled', 0)
    code += set_i(tf, 'selectable', 0) + set_i(tf, 'mouseEnabled', 0)
    return code


def hover(me):
    over = set_d(me, '_alpha', 70.0) + RETURN
    out = set_d(me, '_alpha', 100.0) + RETURN
    return (me + push_cp('onRollOver') + define_func(over) + SET_MEMBER +
            me + push_cp('onRollOut') + define_func(out) + SET_MEMBER)


def fscommand_fixed(cmd, arg):
    return push_cp('FSCommand:' + cmd) + push_cp(arg) + b'\x9a\x01\x00\x00'


def button(parts, name, depth, x, y, w, h, text, cmd, arg='', fill=0x150E08, border=0x5C4328, bw=1.0):
    me = path(parts + [name])
    code = new_clip(parts, name, depth)
    code += set_d(me, '_x', x) + set_d(me, '_y', y)
    code += draw_box(me, w, h, fill, 88.0, border, bw)
    code += label(parts + [name], 'lbl', 1, 3.0, (h - 18.0) / 2 + 2.0, w - 6.0, text)
    if cmd:
        code += set_i(me, 'useHandCursor', 1)
        code += me + push_cp('onRelease') + define_func(fscommand_fixed(cmd, arg) + RETURN) + SET_MEMBER
        code += hover(me)
    return code


def bar(parts, name, depth, x, y, row):
    """Barra de un deslizador: fondo, relleno ("fill", el plugin le cambia _xscale) y clic con la x del ratón."""
    me = path(parts + [name])
    fill = path(parts + [name, 'fill'])
    code = new_clip(parts, name, depth)
    code += set_d(me, '_x', x) + set_d(me, '_y', y)
    code += draw_box(me, BAR_W, BAR_H, 0x0C0805, 90.0, 0x5C4328, 1.0)
    code += new_clip(parts + [name], 'fill', 1)
    code += draw_box(fill, BAR_W - 2, BAR_H - 2, 0xB8934C, 85.0, None, 0, 1.0, 1.0)
    code += set_d(fill, '_xscale', 0.0)
    code += set_i(me, 'useHandCursor', 1)
    # onRelease: fscommand("Espejo_Bar", row + ":" + this._xmouse)
    this_xmouse = push_cp('this') + GET_VARIABLE + push_cp('_xmouse') + GET_MEMBER
    body = push_cp('FSCommand:Espejo_Bar') + push_cp('%d:' % row) + this_xmouse + ADD2 + b'\x9a\x01\x00\x00' + RETURN
    code += me + push_cp('onRelease') + define_func(body) + SET_MEMBER
    return code


def build():
    for s in ['_root', 'createEmptyMovieClip', 'attachMovie', 'ContainerEntryText', 'TextField', 'text']:
        cp(s)
    parts_code = []  # (nombre de función, cuerpo): cada cuerpo < 64 KB
    init = b''
    # botón sobre el muñeco
    init += button([], 'Espejo_btn', 410, BTN_X, BTN_Y, BTN_W, BTN_H, 'Customize [Z]', 'Espejo_Toggle',
                   fill=0x24160C, border=0xB8934C, bw=1.2)
    # panel
    P = ['Espejo_panel']
    pc = path(P)
    init += new_clip([], 'Espejo_panel', 411)
    init += set_d(pc, '_x', PANEL_X) + set_d(pc, '_y', PANEL_Y) + set_i(pc, '_visible', 0)
    init += draw_box(pc, PANEL_W, PANEL_H, 0x120C07, 82.0, 0x4A331E, 1.0)
    init += label(P, 'hdr', 2, 6.0, 4.0, PANEL_W - 12.0, 'Customize')
    tab_w = (PANEL_W - 10.0 - 5 * 2.0) / len(TABS)
    for i, t in enumerate(TABS):
        init += button(P, 'tab%d' % i, 10 + i, 5.0 + i * (tab_w + 2.0), 28.0, tab_w, 22.0, t, 'Espejo_Tab', str(i))
    parts_code.append(('Espejo_InitBase', init))
    for r in range(ROWS):
        init = b''
        R = P + ['row%d' % r]
        rc = path(R)
        y = ROW_Y0 + r * ROW_H
        init += new_clip(P, 'row%d' % r, 30 + r)
        init += set_d(rc, '_x', 0.0) + set_d(rc, '_y', y)
        init += label(R, 'lbl', 1, 4.0, 3.0, 114.0, '')
        init += button(R, 'prev', 2, 116.0, 2.0, 18.0, 22.0, '<', 'Espejo_Step', '%d:-1' % r)
        init += bar(R, 'bar', 3, BAR_X, 7.0, r)
        init += button(R, 'next', 4, BAR_X + BAR_W + 4.0, 2.0, 18.0, 22.0, '>', 'Espejo_Step', '%d:1' % r)
        init += label(R, 'val', 5, BAR_X + BAR_W + 24.0, 3.0, 50.0, '')
        init += set_i(rc, '_visible', 0)
        parts_code.append(('Espejo_InitRow%d' % r, init))
    init = b''
    by = PANEL_H - 32.0
    init += button(P, 'applyBtn', 60, 5.0, by, 110.0, 26.0, 'Apply', 'Espejo_Apply', fill=0x24160C, border=0xB8934C, bw=1.2)
    init += button(P, 'discardBtn', 61, 120.0, by, 110.0, 26.0, 'Discard', 'Espejo_Discard')
    init += button(P, 'zoomBtn', 62, 235.0, by, 110.0, 26.0, 'Zoom', 'Espejo_Zoom')
    parts_code.append(('Espejo_InitButtons', init))

    main = b''
    caller = b''
    for name, body in parts_code:
        assert len(body) < 65000, (name, len(body))
        main += push_cp('_root') + GET_VARIABLE + push_cp(name) + define_func(body + RETURN) + SET_MEMBER
        caller += push_i(0) + push_cp('_root') + GET_VARIABLE + push_cp(name) + CALL_METHOD_POP
    # _root.Espejo_InitUI() rehace todo (el plugin la llama si el panel no existe)
    main += push_cp('_root') + GET_VARIABLE + push_cp('Espejo_InitUI') + define_func(caller + RETURN) + SET_MEMBER
    main += push_i(0) + push_cp('_root') + GET_VARIABLE + push_cp('Espejo_InitUI') + CALL_METHOD_POP
    main += b'\x00'
    pool = struct.pack('<H', len(constants)) + b''.join(s.encode('utf-8') + b'\x00' for s in constants)
    return b'\x88' + struct.pack('<H', len(pool)) + pool + main


def main():
    data = build()
    with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Generado por tools/gen_ui.py: no editar a mano.\n#pragma once\n\n#include <array>\n#include <cstddef>\n\n')
        f.write('namespace espejo::ui\n{\n\n')
        f.write('inline constexpr int kRows = %d;\ninline constexpr double kBarWidth = %.1f;\n\n' % (ROWS, BAR_W))
        f.write('inline const std::array<std::byte, %d> kActions = {\n' % len(data))
        for i in range(0, len(data), 16):
            f.write('    ' + ', '.join('std::byte{0x%02X}' % b for b in data[i:i + 16]) + ',\n')
        f.write('};\n\n} // namespace espejo::ui\n')
    print('EspejoUi.h: %d bytes de acciones, %d constantes' % (len(data), len(constants)))


if __name__ == '__main__':
    main()
