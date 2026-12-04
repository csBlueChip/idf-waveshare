#!/usr/bin/env python3
"""Demo game pictures for SD:/images (sd/images): rooms 320 x 172 landscape
(hall, library, library_lit, garden) and RGBA item sprites (candle, coin).
    python3 tools/mkpics.py sd/images"""
import random
import sys
from PIL import Image, ImageDraw

W, H = 320, 172
out = sys.argv[1] if len(sys.argv) > 1 else "."
random.seed(7)


def vgrad(d, box, top, bot):
	x0, y0, x1, y1 = box
	for y in range(y0, y1):
		t = (y - y0) / max(1, y1 - y0 - 1)
		c = tuple(int(a + (b - a) * t) for a, b in zip(top, bot))
		d.line([(x0, y), (x1 - 1, y)], fill=c)


def hall():
	im = Image.new("RGB", (W, H))
	d = ImageDraw.Draw(im)
	vgrad(d, (0, 0, W, 128), (52, 50, 60), (78, 74, 82))
	# stone blocks
	for row, y in enumerate(range(0, 128, 16)):
		off = 0 if row % 2 else 20
		for x in range(-off, W, 40):
			s = random.randint(-8, 8)
			d.rectangle([x + 1, y + 1, x + 38, y + 14], fill=(70 + s, 67 + s, 76 + s))
	# floor
	vgrad(d, (0, 128, W, H), (60, 48, 38), (34, 26, 20))
	for x in range(-200, W, 36):
		d.line([(x + 160, 128), (x * 2 + 160 - 160, H)], fill=(48, 38, 30))
	# high arched window and light beam
	d.rectangle([140, 14, 180, 56], fill=(170, 200, 230))
	d.pieslice([140, 2, 180, 26], 180, 360, fill=(170, 200, 230))
	d.line([(160, 4), (160, 56)], fill=(60, 60, 70), width=2)
	d.line([(140, 34), (180, 34)], fill=(60, 60, 70), width=2)
	beam = Image.new("RGB", (W, H), (230, 220, 170))
	mask = Image.new("L", (W, H), 0)
	ImageDraw.Draw(mask).polygon([(142, 56), (178, 56), (230, H), (110, H)], fill=60)
	im.paste(beam, (0, 0), mask)
	# doors north (centre back) and east (right)
	d.rectangle([270, 60, 300, 128], fill=(50, 32, 20))
	d.pieslice([270, 48, 300, 72], 180, 360, fill=(50, 32, 20))
	d.ellipse([292, 94, 296, 98], fill=(200, 170, 60))
	return im


def libraryRoom():
	im = Image.new("RGB", (W, H), (40, 26, 18))
	d = ImageDraw.Draw(im)
	vgrad(d, (0, 0, W, 136), (58, 38, 26), (44, 28, 20))
	# shelves left and right
	cols = [(150, 40, 40), (40, 90, 140), (60, 120, 60), (170, 130, 40), (110, 60, 120), (180, 160, 120)]
	for sx0, sx1 in ((6, 116), (204, 314)):
		d.rectangle([sx0, 8, sx1, 136], fill=(70, 44, 26))
		for sy in range(14, 130, 30):
			x = sx0 + 4
			while x < sx1 - 6:
				w = random.randint(5, 9)
				h = random.randint(18, 26)
				d.rectangle([x, sy + 26 - h, x + w - 1, sy + 25], fill=random.choice(cols))
				x += w + 1
			d.rectangle([sx0, sy + 26, sx1, sy + 29], fill=(96, 62, 36))
	# fireplace in the middle
	d.rectangle([126, 70, 194, 136], fill=(110, 100, 96))
	d.rectangle([118, 64, 202, 72], fill=(130, 120, 114))
	d.rectangle([138, 90, 182, 136], fill=(20, 14, 12))
	for i in range(5):
		x = 144 + i * 8
		d.polygon([(x, 136), (x + 8, 136), (x + 4, 110 - random.randint(0, 12))], fill=(240, 120 + i * 20, 30))
	# floor and rug
	vgrad(d, (0, 136, W, H), (70, 46, 30), (40, 26, 18))
	d.ellipse([100, 146, 220, 170], fill=(120, 30, 34))
	return im


def garden():
	im = Image.new("RGB", (W, H))
	d = ImageDraw.Draw(im)
	vgrad(d, (0, 0, W, 90), (110, 170, 230), (200, 225, 240))
	d.ellipse([20, 14, 70, 34], fill=(245, 245, 250))
	d.ellipse([46, 8, 96, 32], fill=(245, 245, 250))
	d.ellipse([220, 20, 280, 38], fill=(245, 245, 250))
	# hedge
	for x in range(-10, W, 22):
		d.ellipse([x, 62, x + 34, 100], fill=(40, 100 + random.randint(-12, 12), 40))
	# grass
	vgrad(d, (0, 90, W, H), (80, 150, 60), (50, 110, 40))
	for _ in range(260):
		x, y = random.randint(0, W), random.randint(92, H)
		d.line([(x, y), (x + random.randint(-2, 2), y - 4)], fill=(40, 120, 40))
	# path to the west door
	d.polygon([(0, 120), (0, 150), (120, 136), (120, 128)], fill=(170, 150, 120))
	# fountain
	stone = (170, 170, 176)
	d.ellipse([170, 116, 290, 150], fill=(120, 120, 128))
	d.ellipse([176, 118, 284, 142], fill=(70, 130, 190))
	d.rectangle([224, 80, 236, 130], fill=stone)
	d.ellipse([206, 74, 254, 88], fill=stone)
	for dx in (-14, -6, 6, 14):
		d.arc([230 + dx - 12, 56, 230 + dx + 12, 110], 180 if dx < 0 else 270, 270 if dx < 0 else 360,
		      fill=(170, 210, 245), width=2)
	# flowers
	for _ in range(30):
		x, y = random.randint(4, 160), random.randint(100, H - 4)
		d.ellipse([x, y, x + 3, y + 3], fill=random.choice([(230, 60, 80), (250, 220, 60), (240, 240, 250)]))
	return im


def sphinx(d, lit):
	"""Lying sphinx, profile facing left, in front of the fire."""
	body  = (200, 160, 80) if lit else (70, 56, 40)
	shade = (160, 120, 56) if lit else (52, 42, 30)
	cloth = (40, 70, 160) if lit else (30, 34, 56)
	strip = (220, 190, 70) if lit else (40, 40, 50)
	d.ellipse([110, 118, 250, 166], fill=body)              # body
	d.ellipse([196, 108, 262, 164], fill=shade)             # haunch
	d.line([(258, 150), (286, 134), (296, 140)], fill=shade, width=4)	# tail
	d.ellipse([290, 134, 302, 146], fill=shade)
	d.rectangle([70, 154, 140, 166], fill=body)             # front legs
	d.ellipse([60, 152, 80, 168], fill=shade)               # paws
	d.ellipse([74, 152, 94, 168], fill=shade)
	d.polygon([(96, 140), (130, 60), (152, 60), (150, 150)], fill=body)	# chest / neck
	d.polygon([(100, 56), (150, 50), (176, 120), (128, 124), (118, 92)], fill=cloth)	# headdress
	if lit:
		for k in range(6):
			y = 62 + k * 10
			d.line([(118 + k * 2, y), (160 + k * 3, y - 4)], fill=strip, width=2)
	d.ellipse([96, 52, 136, 100], fill=body)                # face
	d.polygon([(96, 76), (88, 84), (98, 86)], fill=body)    # nose
	d.rectangle([98, 98, 106, 116], fill=shade)             # beard
	if lit:
		d.ellipse([104, 68, 112, 74], fill=(255, 255, 255))	# eye
		d.ellipse([106, 69, 110, 73], fill=(20, 20, 20))
		d.line([(102, 64), (114, 62)], fill=(60, 40, 20), width=2)	# brow
		d.line([(98, 90), (106, 91)], fill=(120, 40, 40), width=2)	# mouth
	else:
		d.ellipse([105, 69, 110, 73], fill=(230, 200, 90))	# a glint: it watches you


def dim(im, f):
	return im.point(lambda v: int(v * f))


def library():
	im = dim(libraryRoom(), 0.45)
	d  = ImageDraw.Draw(im)
	for i in range(5):					# the fire stays bright
		x = 144 + i * 8
		d.polygon([(x, 136), (x + 8, 136), (x + 4, 112 - (i % 3) * 5)], fill=(240, 120 + i * 20, 30))
	sphinx(d, False)
	return im


def libraryLit():
	im = libraryRoom()
	d  = ImageDraw.Draw(im)
	sphinx(d, True)
	glow = Image.new("RGB", (W, H), (255, 210, 120))		# candle light from the left
	mask = Image.new("L", (W, H), 0)
	ImageDraw.Draw(mask).ellipse([-120, -40, 220, 220], fill=40)
	im.paste(glow, (0, 0), mask)
	return im


def candle():
	im = Image.new("RGBA", (16, 32), (0, 0, 0, 0))
	glow = Image.new("RGBA", (16, 32), (0, 0, 0, 0))
	g = ImageDraw.Draw(glow)
	for r, a in ((8, 40), (6, 70), (4, 110)):
		g.ellipse([8 - r, 7 - r, 8 + r, 7 + r], fill=(255, 200, 90, a))
	im = Image.alpha_composite(im, glow)
	d = ImageDraw.Draw(im)
	d.ellipse([1, 27, 15, 31], fill=(110, 100, 80, 255))		# holder
	d.rectangle([5, 13, 11, 29], fill=(235, 230, 210, 255))	# wax
	d.line([(8, 13), (8, 10)], fill=(30, 30, 30, 255))		# wick
	d.ellipse([5, 2, 11, 12], fill=(255, 180, 50, 255))		# flame
	d.ellipse([7, 6, 9, 11], fill=(255, 245, 200, 255))
	return im


def coin():
	im = Image.new("RGBA", (12, 12), (0, 0, 0, 0))
	d = ImageDraw.Draw(im)
	d.ellipse([0, 0, 11, 11], fill=(200, 150, 30, 255))
	d.ellipse([1, 1, 10, 10], fill=(240, 200, 60, 255))
	d.ellipse([3, 2, 6, 5], fill=(255, 250, 210, 255))
	return im


for name, fn in (("candle", candle), ("coin", coin), ("hall", hall), ("library", library), ("library_lit", libraryLit), ("garden", garden)):
	fn().save(f"{out}/{name}.png", optimize=True)
	print(name)
