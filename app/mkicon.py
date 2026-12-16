"""Draws the app icon: a controller sending a signal."""
import sys
from PIL import Image, ImageDraw, ImageFont

S = 4
image = Image.new('RGB', (512 * S, 512 * S))
draw = ImageDraw.Draw(image)
for y in range(512 * S):
    t = y / (512 * S)
    draw.line([(0, y), (512 * S, y)], fill=(int(26 + 20 * t), int(38 + 50 * t), int(80 + 110 * t)))
box = lambda *v: [x * S for x in v]
white, blue = (240, 243, 250), (94, 155, 255)
for r in (60, 100, 140):
    draw.arc(box(256 - r, 190 - r, 256 + r, 190 + r), 225, 315, fill=blue, width=14 * S)
draw.rounded_rectangle(box(116, 190, 396, 330), 66 * S, fill=white)
draw.ellipse(box(96, 226, 206, 376), fill=white)
draw.ellipse(box(306, 226, 416, 376), fill=white)
dark = (30, 44, 88)
draw.rounded_rectangle(box(158, 248, 222, 268), 5 * S, fill=dark)
draw.rounded_rectangle(box(180, 226, 200, 290), 5 * S, fill=dark)
for x, y in ((322, 232), (322, 284), (296, 258), (348, 258)):
    draw.ellipse(box(x - 13, y - 13, x + 13, y + 13), fill=dark)
font = ImageFont.truetype(sys.argv[1], 54 * S)
draw.text((256 * S, 424 * S), 'AnyzBluetooth', font=font, fill=white, anchor='mm')
image.resize((512, 512), Image.LANCZOS).save(sys.argv[2])
