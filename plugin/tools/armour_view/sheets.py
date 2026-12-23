r"""Procedural Armor Destruction - sheets of one armour struck by every kind of weapon and spell (armour_view). From the plugin folder, after armour_view is built
into work\: py tools\armour_view\sheets.py"""
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw, ImageFont

KINDS = [('none', 'Intacte'), ('blunt', 'Masse, marteau, poings'), ('blade', 'Épée, hache, dague'), ('pierce', 'Flèche, carreau'), ('stone', 'Sort de pierre'),
         ('fire', 'Feu'), ('frost', 'Froid'), ('shock', 'Foudre'), ('acid', 'Acide, poison'), ('shadow', 'Ombre, nécrotique')]
SETS = [('acier', 'Armure d’acier', 0, -17, 66), ('fourrure', 'Armure de fourrure', 1, -32, 66)]
W, H = 560, 640
big, small = (ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', n) for n in (40, 27))


def one(job):
    name, cls, z, tall, kind, n = job
    out = f'work/av_{name}_{kind}_{n}.ppm'
    o = subprocess.run([os.path.abspath('work/armour_view.exe'), f'work/{name}.padm', 'shaders/PAD', out, kind, str(n), str(cls), 'f', str(z), str(tall), '11'], capture_output=True, text=True)
    print(name, o.stdout.strip()[:110])
    i = Image.open(out)
    w = int(i.height * W / H)
    return i.crop(((i.width - w) // 2, 0, (i.width + w) // 2, i.height)).resize((W, H), Image.LANCZOS)


for name, title, cls, z, tall in SETS:
    for n, when in ((5, '5 coups'), (18, '18 coups')):
        with ThreadPoolExecutor(5) as ex:
            ims = list(ex.map(one, [(name, cls, z, tall, k, n) for k, _ in KINDS]))
        s = Image.new('RGB', (5 * W, 70 + 2 * (H + 44)), (24, 25, 28))
        d = ImageDraw.Draw(s)
        d.text((16, 10), f'{title} — après {when} du même type', font=big, fill=(240, 235, 225))
        for k, (i, (_, label)) in enumerate(zip(ims, KINDS)):
            x, y = k % 5 * W, 70 + k // 5 * (H + 44)
            s.paste(i, (x, y + 44))
            d.text((x + 14, y + 4), label, font=small, fill=(240, 190, 90))
        s.save(f'../apercu_{name}_{n}.png')

# 0.24.0: slashes and dents from near by
NEAR = [('acier', 'Acier', 0, 2, 30), ('fourrure', 'Fourrure', 1, -24, 34)]
s = Image.new('RGB', (4 * W, 70 + 2 * (H + 44)), (24, 25, 28))
d = ImageDraw.Draw(s)
d.text((16, 10), 'Gros plans : bosses et entailles', font=big, fill=(240, 235, 225))
for r, (name, title, cls, z, tall) in enumerate(NEAR):
    for k, (kind, n, label) in enumerate((('blunt', 2, '2 coups de masse'), ('blunt', 10, '10 coups de masse'), ('blade', 2, '2 coups d’épée'), ('blade', 10, '10 coups d’épée'))):
        x, y = k * W, 70 + r * (H + 44)
        s.paste(one((name, cls, z, tall, kind, n)), (x, y + 44))
        d.text((x + 14, y + 4), f'{title} : {label}', font=small, fill=(240, 190, 90))
s.save('../apercu_gros_plans.png')
