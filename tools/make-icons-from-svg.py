#!/usr/bin/env python3
"""Bake pixel-art SVGs into the ARGB8888 arrays that icons.c carries.

Each icon is rasterised at its own size with nearest-neighbour scaling, so a
pixel-art square stays a square and the edges never go soft. The colour is
left white and neutral so the interface can tint it at runtime; only the
heart is baked red, because a favourite is red whatever the theme is.

    python3 tools/make-icons-from-svg.py <carpeta-svg> <salida.c>

Writes one C array and one lv_image_dsc_t per SVG, named after the file.
"""
import os
import subprocess
import sys
import tempfile

# ARGB8888 as LVGL stores it: blue, green, red, alpha.
def pixel(px):
    r, g, b, a = px
    return f"0x{b:02x}, 0x{g:02x}, 0x{r:02x}, 0x{a:02x}"


def bake(path, name, size, tint=None):
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        from PIL import Image
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        px = im.load()
        out = []
        for y in range(size):
            for x in range(size):
                r, g, b, a = px[x, y]
                if a == 0:
                    out.append("0x00, 0x00, 0x00, 0x00")
                    continue
                if tint:
                    r, g, b = tint
                out.append(pixel((r, g, b, a)))
        return out


def bake_combo(srcdir, size):
    """Shuffle and repeat at once, for the endless-shuffle mode. Both glyphs
    are the set's own, only placed together: the shuffle fills the square and
    the loop sits in its corner."""
    import tempfile
    from PIL import Image
    def render(fn, n):
        with tempfile.TemporaryDirectory() as tmp:
            png = os.path.join(tmp, "i.png")
            subprocess.run(
                ["magick", "-background", "none", os.path.join(srcdir, fn + ".svg"),
                 "-filter", "point", "-resize", f"{n}x{n}", png],
                check=True, capture_output=True,
            )
            im = Image.open(png).convert("RGBA")
            return im if im.size == (n, n) else im.resize((n, n), Image.NEAREST)
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    sh = render("shuffle", size)
    im.paste(sh, (0, 0), sh)
    badge = int(size * 0.5)
    rp = render("repeat", badge)
    im.paste(rp, (size - badge, size - badge), rp)
    out = []
    px = im.load()
    for y in range(size):
        for x in range(size):
            r, g, b, a = px[x, y]
            out.append("0x00, 0x00, 0x00, 0x00" if a == 0 else f"0xff, 0xff, 0xff, 0x{a:02x}")
    return out


def bake_wifi_off(path, size):
    """The wifi drawing with nothing lit: the same icon, more transparent."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        px = im.load()
        out = []
        for y in range(size):
            for x in range(size):
                r, g, b, a = px[x, y]
                out.append("0x00, 0x00, 0x00, 0x00" if a == 0 else "0xff, 0xff, 0xff, 0x46")
        return out


def bake_wifi(path, size, waves):
    """The wifi signal: one drawing, with fewer waves lit the weaker it is.
    The waves are separate pieces in the art, so they are picked up one by
    one from the outside in -- the wave is taken away whole, never cut."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        px = im.load()
        seen = set()
        piezas = []
        for y in range(size):
            for x in range(size):
                if px[x, y][3] > 0 and (x, y) not in seen:
                    comp = []
                    st = [(x, y)]
                    seen.add((x, y))
                    while st:
                        a, b = st.pop()
                        comp.append((a, b))
                        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1),
                                       (1, 1), (-1, -1), (1, -1), (-1, 1)):
                            nx, ny = a + dx, b + dy
                            if 0 <= nx < size and 0 <= ny < size and px[nx, ny][3] > 0 and (nx, ny) not in seen:
                                seen.add((nx, ny))
                                st.append((nx, ny))
                    piezas.append(comp)
        # inner first: the dot at the bottom, then the waves outward
        piezas.sort(key=lambda c: -(sum(p[1] for p in c) / len(c)))
        out = ["0x00, 0x00, 0x00, 0x00"] * (size * size)
        for comp in piezas[:waves]:
            for (x, y) in comp:
                out[y * size + x] = "0xff, 0xff, 0xff, 0xff"
        return out


def bake_alert(src, size):
    """The low battery: the body in the fixed red of the warning, and the
    mark inside in white. Both colours are baked in, because the warning is
    carried by the shape and must read the same in any theme."""
    import tempfile
    from PIL import Image, ImageDraw
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", src, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        px = im.load()
        for y in range(size):
            for x in range(size):
                r, g, b, a = px[x, y]
                if a == 0:
                    px[x, y] = (0, 0, 0, 0)
                else:
                    px[x, y] = (229, 57, 53, 255)
        d = ImageDraw.Draw(im)
        s_ = size / 38.0
        d.rectangle([16 * s_, 11 * s_, 19 * s_, 21 * s_], fill=(255, 255, 255, 255))
        d.rectangle([16 * s_, 23 * s_, 19 * s_, 26 * s_], fill=(255, 255, 255, 255))
        out = []
        px = im.load()
        for y in range(size):
            for x in range(size):
                r, g, b, a = px[x, y]
                if a == 0:
                    out.append("0x00, 0x00, 0x00, 0x00")
                else:
                    out.append(f"0x{b:02x}, 0x{g:02x}, 0x{r:02x}, 0x{a:02x}")
        return out


def bake_bolt(src, canvas, bolt):
    """The charging bolt: the zap drawn at its own crisp size and centred on
    the battery's canvas, so it lays over the shell where the old one did."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", src, "-filter", "point",
             "-resize", f"{bolt}x{bolt}", png],
            check=True, capture_output=True,
        )
        small = Image.open(png).convert("RGBA")
        if small.size != (bolt, bolt):
            small = small.resize((bolt, bolt), Image.NEAREST)
        im = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
        im.paste(small, ((canvas - bolt) // 2, (canvas - bolt) // 2), small)
        px = im.load()
        out = []
        for y in range(canvas):
            for x in range(canvas):
                r, g, b, a = px[x, y]
                if a == 0:
                    out.append("0x00, 0x00, 0x00, 0x00")
                else:
                    out.append(f"0xff, 0xff, 0xff, 0x{a:02x}")
        return out


def bake_filled_heart(src, size):
    """The heart as a favourite: the same outline, its inside filled solid in
    the fixed red -- liked is red whoever is looking."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", src, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        px = im.load()
        seen = set()
        stack = [(0, 0)]
        while stack:
            x, y = stack.pop()
            if (x, y) in seen or x < 0 or y < 0 or x >= size or y >= size:
                continue
            seen.add((x, y))
            if px[x, y][3] != 0:
                continue
            stack += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
        out = []
        for y in range(size):
            for x in range(size):
                if px[x, y][3] == 0 and (x, y) in seen:
                    out.append("0x00, 0x00, 0x00, 0x00")
                else:
                    out.append("0x35, 0x39, 0xe5, 0xff")  # red #E53935, BGRA
        return out


def bake_playfill(path, size):
    """The play triangle with its inside filled solid, keeping the retro look:
    the set's own outline (its chunky 2-pixel steps) plus the interior filled
    cell by cell on the same grid, so the edges keep the pixel rhythm instead
    of turning into a smooth vector edge. Two pixels to the right of the
    geometric centre, where the eye reads it as centred -- the mass of a
    triangle sits at its base, so centring the box alone leaves it looking
    shifted left. The set ships solid pause and stop but no solid play."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        k = size / 24.0
        shift = int(round(2 * k))          # el ajuste óptico: 2 píxeles de retícula
        shifted = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        shifted.paste(im, (shift, 0))
        spx = shifted.load()
        # el triángulo que traza el contorno, desplazado con él
        A = ((9 + 2) * k, 5 * k); B = ((16 + 2) * k, 12 * k); C = ((9 + 2) * k, 17 * k)
        def inside(x, y):
            def side(p, q):
                return (x - p[0]) * (q[1] - p[1]) - (y - p[1]) * (q[0] - p[0])
            d1, d2, d3 = side(A, B), side(B, C), side(C, A)
            neg = d1 < 0 or d2 < 0 or d3 < 0
            pos = d1 > 0 or d2 > 0 or d3 > 0
            return not (neg and pos)
        # El borde del relleno se cuantiza a la misma retícula que el contorno
        # (escalones de 2 celdas = 4 píxeles a tamaño final): una línea recta
        # fina se come los escalones gordos del contorno en la parte de arriba
        # y el borde superior quedaba más fino que el inferior. Cuantizado, los
        # dos bordes siguen el mismo ritmo de píxeles, que es el estilo retro.
        def edge_x(cell_y):
            if cell_y <= 12:
                xe = 11 + (cell_y - 5)          # borde superior
            else:
                xe = 18 - (cell_y - 12) * 1.4    # borde inferior
            return 2 * round(xe / 2)
        out = []
        for y in range(size):
            for x in range(size):
                cell_x = int(x // k); cell_y = int(y // k)
                if spx[x, y][3] > 0:
                    fill = True
                elif 5 <= cell_y <= 17:
                    # el triángulo va del borde izquierdo (donde está la barra)
                    # hasta el borde derecho calculado
                    fill = 11 <= cell_x <= edge_x(cell_y)
                else:
                    fill = False
                # La línea pegada a la izquierda: una línea más, del mismo
                # grosor, junto al canto del triángulo.
                if 3 <= cell_y <= 20 and 7 <= cell_x <= 8:
                    fill = True
                out.append("0xff, 0xff, 0xff, 0xff" if fill else "0x00, 0x00, 0x00, 0x00")
        return out


def bake_skip(size, right):
    """Skip forward/back in the set's pixel language: the play triangle with
    the bar on the other side, same chunky rhythm (two cells every two rows).
    The set ships no skip glyph, so this one is drawn by us -- 21 cells of
    2 pixels at the icon's 42, the same grid the play uses at its 48."""
    k = size / 21.0
    # en celdas de 21: filas 2..17, el triángulo y la barra. Simétricos:
    # adelante base=4 punta=10 barra=15-16; atrás el espejo.
    if right:
        base, apex, bar0, bar1 = 4, 10, 15, 16
    else:
        base, apex, bar0, bar1 = 16, 10, 4, 5
    def edge(cell_y):
        if right:
            if cell_y <= 9:
                return base + 2 * ((cell_y - 2) // 2)
            return apex - 2 * ((cell_y - 10) // 2)
        if cell_y <= 9:
            return base - 2 * ((cell_y - 2) // 2)
        return apex + 2 * ((cell_y - 10) // 2)
    out = []
    for y in range(size):
        for x in range(size):
            cell_x = int(x // k); cell_y = int(y // k)
            fill = False
            if 2 <= cell_y <= 17:
                e = edge(cell_y)
                lo, hi = (base, e) if right else (e, base)
                fill = lo <= cell_x <= hi
            if bar0 <= cell_x <= bar1 and 2 <= cell_y <= 17:
                fill = True
            out.append("0xff, 0xff, 0xff, 0xff" if fill else "0x00, 0x00, 0x00, 0x00")
    return out


def bake_shift(path, size, dx):
    """The plain glyph moved dx pixels right. The pause and the stop sit one
    line right of centre so they line up with the play triangle, which carries
    the same shift for the eye to read it as centred."""
    import tempfile
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{size}x{size}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.NEAREST)
        moved = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        moved.paste(im, (dx, 0))
        px = moved.load()
        out = []
        for y in range(size):
            for x in range(size):
                a = px[x, y][3]
                out.append("0xff, 0xff, 0xff, 0xff" if a > 0 else "0x00, 0x00, 0x00, 0x00")
        return out


def bake_pause(path, size):
    """The set's solid pause, drawn as tall as the play. The play triangle runs
    36 of the 48 and the pause only 32, which reads as the pause sitting short
    beside it -- the original button keeps them equal. Rendered at 9/8 and
    cropped back, so the proportions stay the set's own. The original
    button keeps the pause exactly centred while the play carries its
    optical nudge, so the pause lands on the disc's centre."""
    import tempfile
    from PIL import Image
    big = int(round(size * 9 / 8))
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "i.png")
        subprocess.run(
            ["magick", "-background", "none", path, "-filter", "point",
             "-resize", f"{big}x{big}", png],
            check=True, capture_output=True,
        )
        im = Image.open(png).convert("RGBA")
        if im.size != (big, big):
            im = im.resize((big, big), Image.NEAREST)
        off = (big - size) // 2
        im = im.crop((off, off, off + size, off + size))
        moved = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        moved.paste(im, (3, 0))
        px = moved.load()
        out = []
        for y in range(size):
            for x in range(size):
                a = px[x, y][3]
                out.append("0xff, 0xff, 0xff, 0xff" if a > 0 else "0x00, 0x00, 0x00, 0x00")
        return out


def bake_badge(srcdir, size, badge_name):
    """The heart with the little mark beside it: plus to mark a favourite, x
    to take it away -- the pair the selection corner needs. The heart fills the
    square and the mark sits in its corner, both glyphs of the set only placed
    together (the same trick as the endless shuffle)."""
    import tempfile
    from PIL import Image
    def render(fn, n):
        with tempfile.TemporaryDirectory() as tmp:
            png = os.path.join(tmp, "i.png")
            subprocess.run(
                ["magick", "-background", "none", os.path.join(srcdir, fn + ".svg"),
                 "-filter", "point", "-resize", f"{n}x{n}", png],
                check=True, capture_output=True,
            )
            im = Image.open(png).convert("RGBA")
            return im if im.size == (n, n) else im.resize((n, n), Image.NEAREST)
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    heart = render("heart", size)
    im.paste(heart, (0, 0), heart)
    badge = int(size * 0.44)
    mark = render(badge_name, badge)
    im.paste(mark, (size - badge, size - badge), mark)
    out = []
    px = im.load()
    for y in range(size):
        for x in range(size):
            r, g, b, a = px[x, y]
            out.append("0x00, 0x00, 0x00, 0x00" if a == 0 else f"0xff, 0xff, 0xff, 0x{a:02x}")
    return out


def main():
    src, dst = sys.argv[1], sys.argv[2]
    # name -> (size, mode). Sizes are the hole each icon fills in the bar and
    # the panel; the pixel grid scales up with nearest neighbour, hard-edged,
    # which is how the old battery art was made too. Modes: tint left white
    # for the theme to colour; "alert" and "heart-fill" bake their own colours.
    PLAN = [
        # battery: one drawing per level, and the warning (fixed red + "!")
        ("battery", "zp_battery", 38, "plain"),
        ("battery-full", "zp_battery_full", 38, "plain"),
        ("battery-medium", "zp_battery_medium", 38, "plain"),
        ("battery-low", "zp_battery_low", 38, "plain"),
        ("battery-low", "zp_battery_alert", 38, "alert"),
        ("zap", "zp_zap", 38, "plain"),
        # volume: five steps, mute to loud
        ("volume-x", "zp_volume_x", 30, "plain"),
        ("volume", "zp_volume", 30, "plain"),
        ("volume-1", "zp_volume_1", 30, "plain"),
        ("volume-2", "zp_volume_2", 30, "plain"),
        ("volume-3", "zp_volume_3", 30, "plain"),
        # wifi: one wave more per level, and the same drawing dimmed
        ("wifi", "zp_wifi_1", 34, "wifi1"),
        ("wifi", "zp_wifi_2", 34, "wifi2"),
        ("wifi", "zp_wifi_3", 34, "wifi3"),
        ("wifi", "zp_wifi_4", 34, "wifi4"),
        ("wifi", "zp_wifi_off", 34, "wifioff"),
        # what is plugged in, and what is playing
        ("headphone", "zp_headphone", 26, "plain"),
        ("airplay", "zp_airplay", 26, "plain"),
        ("play", "zp_play_status", 26, "plain"),
        ("pause", "zp_pause_status", 26, "plain"),
        # the transport on the panel's big button
        ("skip", "zp_skip_back", 42, "skipback"),
        ("skip", "zp_skip_forward", 42, "skipfwd"),
        ("play", "zp_play_lg", 48, "plain"),
        ("play", "zp_play_solid", 48, "playfill"),
        ("pause", "zp_pause_lg", 48, "plain"),
        ("stop", "zp_stop_lg", 48, "plain"),
        # the solid pair, kept for the player's own buttons
        ("pause-solid", "zp_pause_solid", 48, "pausebig"),
        ("stop-solid", "zp_stop_solid", 48, "plain"),
        # repeat, one, shuffle, and the endless shuffle (both glyphs together)
        ("repeat", "zp_repeat", 30, "plain"),
        ("repeat-1", "zp_repeat_1", 30, "plain"),
        ("shuffle", "zp_shuffle", 30, "plain"),
        ("shuffle", "zp_shuffle_repeat", 30, "combo"),
        ("star", "zp_star", 32, "plain"),
        # the favourite: contour when not marked, solid red when marked
        ("heart", "zp_heart", 32, "plain"),
        ("heart", "zp_heart_fill", 32, "heartfill"),
        # the selection corner: mark a favourite, take one away, and the
        # favourites hub (a plain heart at the corner's own size)
        ("heart", "zp_heart_plus", 34, "badge:plus"),
        ("heart", "zp_heart_x", 34, "badge:x"),
        ("heart", "zp_heart_corner", 34, "plain"),
    ]

    lines = []
    names = []
    for fn, name, size, mode in PLAN:
        path = os.path.join(src, fn + ".svg")
        if mode == "alert":
            data = bake_alert(path, size)
        elif mode == "heartfill":
            data = bake_filled_heart(path, size)
        elif mode == "bolt24":
            data = bake_bolt(path, size, 16)
        elif mode == "wifioff":
            data = bake_wifi_off(path, size)
        elif mode == "skipback":
            data = bake_skip(size, False)
        elif mode == "skipfwd":
            data = bake_skip(size, True)
        elif mode == "playfill":
            data = bake_playfill(path, size)
        elif mode == "pausebig":
            data = bake_pause(path, size)
        elif mode.startswith("shift:"):
            data = bake_shift(path, size, int(mode.split(":", 1)[1]))
        elif mode == "combo":
            data = bake_combo(src, size)
        elif mode.startswith("badge:"):
            data = bake_badge(src, size, mode.split(":", 1)[1])
        elif mode.startswith("wifi"):
            waves = int(mode[-1])
            data = bake_wifi(path, size, waves)
        else:
            data = bake(path, name, size, (255, 255, 255))
        names.append((name, size))
        cuerpo = ",\n\t".join(", ".join(data[i:i + 12]) for i in range(0, len(data), 12))
        lines.append(f"static const uint8_t {name}_data[] = {{\n\t{cuerpo}\n}};\n")
        lines.append(
            f"const lv_image_dsc_t {name} = {{\n"
            f"\t.header = {{\n\t\t.magic = LV_IMAGE_HEADER_MAGIC,\n"
            f"\t\t.cf = LV_COLOR_FORMAT_ARGB8888,\n\t\t.w = {size},\n\t\t.h = {size},\n"
            f"\t\t.stride = {size * 4},\n\t}},\n"
            f"\t.data_size = sizeof({name}_data),\n\t.data = {name}_data,\n}};\n"
        )

    with open(dst, "w") as f:
        f.write("/* Generated by tools/make-icons-from-svg.py from Pixelarticons (MIT).\n"
                " * Copyright (c) halfmage/pixelarticons. Distributed under the MIT\n"
                " * licence; see LICENSE-pixelarticons in this repository.\n"
                " *\n"
                " * The bar and panel icons, on the square pixel grid of the rest of the\n"
                " * interface, left white so the theme can tint them. Two keep their own\n"
                " * colours and are never tinted: the low battery, whose warning is carried\n"
                " * by the shape, and the heart, where a favourite is red whoever is\n"
                " * looking. */\n"
                "#include <stdint.h>\n#include \"lvgl/lvgl.h\"\n\n")
        f.write("\n".join(lines))
    # The header beside the source, so the two cannot drift apart.
    hdr = os.path.splitext(dst)[0] + ".h"
    with open(hdr, "w") as f:
        f.write("#pragma once\n\n"
                "/* Generated by tools/make-icons-from-svg.py from Pixelarticons (MIT),\n"
                " * Copyright (c) halfmage/pixelarticons. See LICENSE-pixelarticons.\n"
                " *\n"
                " * The status bar and quick panel icons, drawn on the same square pixel grid\n"
                " * as the rest of the interface and left monochrome so the theme can tint\n"
                " * them its own colour. Two keep their colours and are never tinted:\n"
                " * zp_battery_alert (the warning is carried by the shape, and its red is\n"
                " * fixed) and zp_heart_fill (a favourite is red, whoever is looking). */\n"
                "#include \"lvgl/lvgl.h\"\n\n")
        for name, size in names:
            f.write(f"extern const lv_image_dsc_t {name};\n")
    print(f"{len(names)} iconos escritos en {dst} y {hdr}")


if __name__ == "__main__":
    main()
