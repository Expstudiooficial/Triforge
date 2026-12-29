"""Render the original TriForge geometric mark into a multi-size Windows ICO.
Requires Pillow only for regenerating; the checked-in icon is the build input.
"""
from PIL import Image, ImageDraw
from pathlib import Path
r=Path(__file__).resolve().parents[1]
# Four authored polygons, identical to the adaptive Android foreground.
size=1080; image=Image.new('RGBA',(size,size),(0,0,0,0));draw=ImageDraw.Draw(image)
def px(p): return tuple(round(v*size/108) for v in p)
draw.rounded_rectangle(px((2,2,106,106)),radius=250,fill='#101820',outline='#283747',width=20)
for color,points in [('#62C6E9',[(23,67),(47,24),(59,24),(35,67),(42,79),(29,79)]),('#5577E8',[(61,24),(85,67),(79,79),(66,79),(73,67),(49,24)]),('#E6F3FA',[(38,61),(70,61),(64,73),(44,73)]),('#62C6E9',[(45,79),(63,79),(54,88)])]:
 draw.polygon([px(p) for p in points],fill=color)
image=image.resize((256,256),Image.Resampling.LANCZOS)
image.save(r/'windows/resources/triforge.ico',sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
image.save(r/'branding/triforge-mark.png')
