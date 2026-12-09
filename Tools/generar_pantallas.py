#!/usr/bin/env python3
"""Dibuja las pantallas que pinta zeropowerd (antes de apagar por batería baja y para pedir la
contraseña de sudo al cambiar de perfil de energía), ya en el formato
del framebuffer del Cardputer Zero (320×170, RGB565 little-endian, sin cabecera), para que el
servicio sólo tenga que copiarla a /dev/fb0 sin LVGL ni fuentes. Necesita Pillow y la fuente
DejaVu Sans (fonts-dejavu-core).

    Tools/generar_pantallas.py

Escribe en assets/screens/ cada pantalla en .rgb565 (lo que se instala) y en .png (para verla):
low-battery y sudo-<plugged|battery>[-wrong].
"""

import os

from PIL import Image, ImageDraw, ImageFont

ANCHO, ALTO = 320, 170
FUENTES = "/usr/share/fonts/truetype/dejavu"
RAIZ = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def fuente(nombre, tamano):
    return ImageFont.truetype(os.path.join(FUENTES, nombre), tamano)


def pantalla_bateria_baja():
    img = Image.new("RGB", (ANCHO, ALTO), (12, 12, 14))
    d = ImageDraw.Draw(img)
    rojo, blanco, gris = (235, 64, 52), (240, 240, 240), (150, 150, 155)

    # Batería vacía con una rayita roja: se entiende sin leer.
    x, y, w, h = 24, 46, 74, 38
    d.rounded_rectangle([x, y, x + w, y + h], radius=6, outline=blanco, width=4)
    d.rounded_rectangle([x + w + 2, y + 11, x + w + 9, y + h - 11], radius=2, fill=blanco)
    d.rectangle([x + 8, y + 8, x + 16, y + h - 8], fill=rojo)

    d.text((118, 40), "Battery empty", font=fuente("DejaVuSans-Bold.ttf", 22), fill=blanco)
    d.text((118, 70), "Switching off…", font=fuente("DejaVuSans.ttf", 17), fill=rojo)

    pequena = fuente("DejaVuSans.ttf", 14)
    d.text((24, 106), "Plug in the charger now to keep it on.", font=pequena, fill=gris)
    d.text((24, 125), "Once off, charge it and press the power", font=pequena, fill=gris)
    d.text((24, 143), "button to turn it back on.", font=pequena, fill=gris)
    return img


# La casilla de la contraseña: zeropowerd pinta encima los puntos (cuadrados de PUNTO px cada
# PASO px desde X0 + 10). Tiene que coincidir con kField* de src/daemon/password_prompt.cpp.
CASILLA = (16, 92, 288, 26)  # x, y, ancho, alto
FONDO_CASILLA = (32, 32, 36)


def pantalla_contrasena(perfil, mal):
    img = Image.new("RGB", (ANCHO, ALTO), (12, 12, 14))
    d = ImageDraw.Draw(img)
    blanco, gris, verde, ambar, rojo = (240, 240, 240), (150, 150, 155), (52, 199, 89), (249, 168, 37), (235, 64, 52)

    enchufado = perfil == "plugged"
    # Un enchufe o una batería, para entenderlo de un vistazo.
    if enchufado:
        d.rounded_rectangle([16, 14, 34, 32], radius=3, fill=verde)
        d.rectangle([20, 6, 23, 14], fill=verde)
        d.rectangle([27, 6, 30, 14], fill=verde)
        d.rectangle([23, 32, 27, 40], fill=verde)
    else:
        d.rounded_rectangle([14, 14, 42, 32], radius=3, outline=ambar, width=3)
        d.rectangle([43, 19, 46, 27], fill=ambar)
        d.rectangle([18, 18, 26, 28], fill=ambar)

    titulo = "Plugged in" if enchufado else "On battery"
    d.text((56, 10), titulo, font=fuente("DejaVuSans-Bold.ttf", 20), fill=blanco)
    normal = fuente("DejaVuSans.ttf", 14)
    d.text((56, 36), "Power profile: needs sudo", font=normal, fill=gris)
    d.text((16, 64), "Password to apply it:", font=normal, fill=blanco)

    x, y, w, h = CASILLA
    d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=4, fill=FONDO_CASILLA,
                        outline=rojo if mal else gris, width=1)
    if mal:
        d.text((16, 124), "Wrong password, try again", font=normal, fill=rojo)
    d.text((16, 148), "ENTER apply   ESC skip   not stored", font=fuente("DejaVuSans.ttf", 12), fill=gris)
    return img


def a_rgb565(img):
    datos = bytearray()
    for r, g, b in img.getdata():
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        datos += v.to_bytes(2, "little")
    return bytes(datos)


def main():
    carpeta = os.path.join(RAIZ, "assets", "screens")
    os.makedirs(carpeta, exist_ok=True)
    pantallas = {"low-battery": pantalla_bateria_baja()}
    for perfil in ("plugged", "battery"):
        pantallas["sudo-" + perfil] = pantalla_contrasena(perfil, False)
        pantallas["sudo-" + perfil + "-wrong"] = pantalla_contrasena(perfil, True)
    for nombre, img in pantallas.items():
        img.save(os.path.join(carpeta, nombre + ".png"))
        with open(os.path.join(carpeta, nombre + ".rgb565"), "wb") as f:
            f.write(a_rgb565(img))


if __name__ == "__main__":
    main()
