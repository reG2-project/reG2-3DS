#!/usr/bin/env python3
# Builds prompts_3ds.png from prompts_colour.png: the Xbox cells become the 3DS's buttons, in the pad binding codes'
# order (the face buttons by position: B, A, Y, X; then L, R and, past Back and Start, ZL, ZR), the face letters white
# as on the console, the other labels redrawn in the cells' own colours; START and SELECT follow as two wide cells.
import os
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUTLINE = (20, 24, 46, 255)
EDGE = (104, 111, 153, 255)
BODY = (64, 73, 115, 255)
SHADE = (44, 53, 77, 255)
INK = (245, 255, 232, 255)
# The cells' dark outline, body, light edge and shade; anything else is a label.
FRAME = {OUTLINE, EDGE, BODY, SHADE}
FONT = {
    'L': ['XX..', 'XX..', 'XX..', 'XX..', 'XXXX'],
    'R': ['XXXX.', 'XX..X', 'XXXX.', 'XX.X.', 'XX..X'],
    'Z': ['XXXX', '...X', '..X.', '.X..', 'XXXX'],
    'S': ['.XX', 'X..', '.X.', '..X', 'XX.'],
    'E': ['XXX', 'X..', 'XX.', 'X..', 'XXX'],
    'T': ['XXX', '.X.', '.X.', '.X.', '.X.'],
    'A': ['.X.', 'X.X', 'XXX', 'X.X', 'X.X'],
    'C': ['.XX', 'X..', 'X..', 'X..', '.XX'],
}
# Xbox cell -> 3DS cell: the face buttons keep their letter, the others get a new label.
FACES = [(1, 0), (0, 1), (3, 2), (2, 3)]
LABELS = [(4, 4, 'L'), (5, 5, 'R'), (8, 8, 'ZL'), (9, 9, 'ZR')]


def write(picture, text, left, top):
    for c in text:
        for y, row in enumerate(FONT[c]):
            for x, bit in enumerate(row):
                if bit == 'X':
                    picture.putpixel((left + x, top + y), INK)
        left += len(FONT[c][0]) + 1


def width(text):
    return sum(len(FONT[c][0]) for c in text) + len(text) - 1


# A 32 by 16 pill, the console's START and SELECT buttons, its label in the middle.
def pill(text):
    picture = Image.new('RGBA', (32, 16))
    insets = [2, 1, 0, 0, 0, 0, 0, 0, 1, 2]
    for row, inset in enumerate(insets):
        y = 3 + row
        for x in range(1 + inset, 31 - inset):
            edge = row in (0, len(insets) - 1) or x in (1 + inset, 30 - inset)
            picture.putpixel((x, y), OUTLINE if edge else (EDGE if row == 1 else (SHADE if row == len(insets) - 2 else BODY)))
    write(picture, text, (32 - width(text)) // 2, 5)
    return picture


def relabel(cell, text):
    labels = [(x, y) for y in range(16) for x in range(16) if cell.getpixel((x, y))[3] and cell.getpixel((x, y)) not in FRAME]
    for p in labels:
        cell.putpixel(p, BODY)
    cx = (min(x for x, _ in labels) + max(x for x, _ in labels) + 1) / 2
    cy = (min(y for _, y in labels) + max(y for _, y in labels) + 1) / 2
    write(cell, text, int(cx - width(text) / 2 + 0.5), int(cy - 2.5 + 0.5))


def main():
    atlas = Image.open(os.path.join(HERE, 'prompts_colour.png')).convert('RGBA')
    out = Image.new('RGBA', (atlas.width + 64, 16))
    out.paste(atlas, (0, 0))
    out.paste(pill('START'), (atlas.width, 0))
    out.paste(pill('SELECT'), (atlas.width + 32, 0))
    for xbox, cell in FACES:
        picture = atlas.crop((xbox * 16, 0, xbox * 16 + 16, 16))
        for y in range(16):
            for x in range(16):
                p = picture.getpixel((x, y))
                if p[3] and p not in FRAME:
                    picture.putpixel((x, y), INK)
        out.paste(picture, (cell * 16, 0))
    for xbox, cell, text in LABELS:
        picture = atlas.crop((xbox * 16, 0, xbox * 16 + 16, 16))
        relabel(picture, text)
        out.paste(picture, (cell * 16, 0))
    out.save(os.path.join(HERE, 'prompts_3ds.png'), optimize=True)


main()
