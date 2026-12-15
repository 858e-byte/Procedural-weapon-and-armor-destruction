r"""Procedural Armor Destruction - a whole person in a broken outfit, from four sides (0.25.0, his idea): cuirass, one gauntlet and one boot left, the other ones
off, with the wearer's own hands, feet, head, forearm and calf. From the plugin folder: py tools\armour_view\person.py"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw, ImageFont

sys.path[:0] = ['tools/damage_lab', 'tools']
import mesh_export as E  # noqa: E402

D = 'C:/Program Files (x86)/Steam/steamapps/common/Skyrim Special Edition/Data/meshes/'
B = D + 'actors/character/character assets/'
f = ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', 30)


def person(name, sex, body, hands, feet, kind):
    parts = []
    for k, p, drop in (('heavy+' + sex, body, (34, 38)), ('heavy hands LEFT', hands, ()), ('heavy boots RIGHT', feet, ()), ('SKIN', B + ('male' if sex == 'm' else 'female') + 'hands_1.nif', ()),
                       ('SKIN', B + ('male' if sex == 'm' else 'female') + 'feet_1.nif', ()), ('SKIN', B + ('male' if sex == 'm' else 'female') + 'head.nif', ())):
        try:
            E.export('work/lab/t.padm', [(k, p)], drop)
            parts.append(open('work/lab/t.padm', 'rb').read()[4:])
        except Exception as e:  # noqa: BLE001
            print('left out', p, str(e)[:80])
    open(f'work/p_{name}.padm', 'wb').write(b'PADM' + b''.join(parts))

    def one(yaw):
        o = f'work/p_{name}_{yaw}.ppm'
        r = subprocess.run([os.path.abspath('work/armour_view.exe'), f'work/p_{name}.padm', 'shaders/PAD', o, kind, '22', '0', 'f', '64', '134', '3'], capture_output=True, text=True,
                           env={**os.environ, 'PAD_YAW': str(yaw)})
        print(name, yaw, r.stdout.strip()[:150].replace('\n', ' | '))
        return Image.open(o).crop((270, 0, 930, 1200)).resize((550, 1000), Image.LANCZOS)
    with ThreadPoolExecutor(4) as ex:
        return list(ex.map(one, (0, 90, 180, 270)))


W = D + '1WR/WR'
rows = [('Homme, Wind Ruler', person('homme', 'm', W + 'cuirassM_1.nif', W + 'gauntletsM_1.nif', W + 'bootsM_1.nif', 'stone')),
        ('Femme, Wind Ruler', person('femme', 'f', W + 'cuirassF_1.nif', W + 'gauntletsF_1.nif', W + 'bootsF_1.nif', 'stone'))]
s = Image.new('RGB', (2200, 2 * 1046), (24, 25, 28))
d = ImageDraw.Draw(s)
for r, (t, ims) in enumerate(rows):
    for k, (i, w) in enumerate(zip(ims, ('face', 'côté', 'dos', 'autre côté'))):
        s.paste(i, (550 * k, 1046 * r + 46))
        d.text((550 * k + 10, 1046 * r + 4), f'{t} : {w}', font=f, fill=(240, 190, 90))
s.save('../apercu_corps_entier.png')
