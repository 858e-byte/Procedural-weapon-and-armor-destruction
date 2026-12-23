"""Procedural Armor Destruction - two outfits in many pieces, worn whole, for under_test.exe: TIWOBA Dawnguard and Modular Mage (Apprentice).
One piece per file, the one of the body slot (which carries the skin) first. Usage: py export.py <folder>   (writes dawn.padm and mage.padm)"""
import os, sys
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path[:0] = [T, os.path.join(T, 'damage_lab')]
import mesh_export as M
D = 'C:/Program Files (x86)/Steam/steamapps/common/Skyrim Special Edition/Data/meshes/'
a, s = D + 'armor/84_dawn/', D + 'Skimped/modular/clothes/mageapprentice/'
DAWN = [(a + f, k) for f, k in (('bikini1dawn_1.nif', 'heavy'), ('abs4dawn_1.nif', 'heavy'), ('gorge1dawn_1.nif', 'heavy'), ('Harness1dawn_1.nif', 'heavy'), ('thigh1dawn_1.nif', 'heavy'), ('should1dawn_1.nif', 'heavy'),
        ('thong1dawn_1.nif', 'heavy'), ('pants1dawn_1.nif', 'heavy'), ('tasset13dawn_1.nif', 'heavy'), ('gaunt1dawn_1.nif', 'heavy'), ('bootsdawn1_1.nif', 'heavy'), ('mask1dawn_1.nif', 'heavy'), ('head7dawn_1.nif', 'heavy'))]
MAGE = [(s + f, 'cloth') for f in ('body/belt_top_1_1.nif', 'skirt/skirt_1.nif', 'stockings/stockings1_1.nif', 'sleeves/sleeve1_1.nif', 'panties/panties_1_1.nif', 'acc/scarf_1.nif', 'acc/mantle_1.nif', 'sleeves/gloves_1_1.nif', 'corset/corset_1.nif')]
for name, L in (('dawn', DAWN), ('mage', MAGE)):
    M.export(os.path.join(sys.argv[1], name + '.padm'), [(k, f) for f, k in L])
