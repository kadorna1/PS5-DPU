#!/usr/bin/env python3
"""Draw the original PS5-DPU Media tile icon."""
from PIL import Image, ImageDraw, ImageFont

out = Image.new("RGBA", (512, 512), (7, 21, 34, 255))
d = ImageDraw.Draw(out)
d.rectangle((0, 0, 511, 14), fill=(36, 200, 212, 255))
d.rounded_rectangle((35, 60, 160, 345), radius=18, fill=(18, 56, 72, 255), outline=(92, 183, 198, 255), width=5)
d.line((60, 124, 135, 124), fill=(110, 223, 229, 255), width=8)
d.rounded_rectangle((358, 42, 477, 356), radius=13, fill=(17, 48, 66, 255), outline=(115, 215, 223, 255), width=5)
d.line((381, 62, 381, 340), fill=(103, 188, 202, 255), width=5)
d.line((455, 62, 455, 340), fill=(103, 188, 202, 255), width=5)
d.arc((173, 102, 343, 272), 205, 25, fill=(73, 221, 225, 255), width=14)
d.arc((173, 102, 343, 272), 25, 205, fill=(73, 221, 225, 255), width=14)
d.polygon(((331, 130), (354, 150), (319, 155)), fill=(73, 221, 225, 255))
d.polygon(((183, 242), (161, 222), (196, 216)), fill=(73, 221, 225, 255))
font_path = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"
font = ImageFont.truetype(font_path, 62)
label = "PS5-DPU"
box = d.textbbox((0, 0), label, font=font)
d.text(((512 - (box[2] - box[0])) // 2, 405), label, font=font, fill=(233, 247, 250, 255))
out.save("assets/title-icon.png")
