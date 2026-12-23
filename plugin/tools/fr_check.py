r"""Procedural Armor Destruction (plan 2, point 37) - every setting of the menu (Settings.h table) and every text key (Text.h)
has its French line in ProceduralArmorDestruction_FRENCH.ini. Lists what is missing. Only reads.  py fr_check.py"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
settings = open(os.path.join(ROOT, 'src', 'Settings.h'), encoding='utf-8').read()
texts = open(os.path.join(ROOT, 'src', 'Text.h'), encoding='utf-8').read()
menu = open(os.path.join(ROOT, 'src', 'Menu.cpp'), encoding='utf-8').read()
others = ''.join(open(os.path.join(ROOT, 'src', f), encoding='utf-8').read() for f in os.listdir(os.path.join(ROOT, 'src')) if f.endswith('.cpp'))
fr = open(os.path.join(ROOT, 'data', 'SKSE', 'Plugins', 'ProceduralArmorDestructionENB_FRENCH.ini'), encoding='utf-8-sig').read()
have = set(re.findall(r'^([A-Za-z_0-9]+)=', fr, re.M))
miss = []
for sec, key, label, hlp in re.findall(r'\{ "(\w+)", "(\w+)", T::k\w+, [^"]*"([^"]*)", "([^"]*)" \}', settings):
    if label and f'S_{sec}_{key}' not in have:
        miss.append(f'S_{sec}_{key}')
    if hlp and f'H_{sec}_{key}' not in have:
        miss.append(f'H_{sec}_{key}')
for key in re.findall(r'\{ "(\w+)", "[^"]*" \}', texts):
    if key not in have:
        miss.append(key)
for key in set(re.findall(r'GetOr\("(\w+)"', menu + others)) - {'S_', 'H_', 'T_', 'ShaderCacheKept'}:
    if key not in have:
        miss.append(key)
for sec in re.findall(r'\{ "([A-Z][a-z]\w*)", "[^"]+" \},', menu[menu.find('kTitles'):]):
    if f'T_{sec}' not in have:
        miss.append(f'T_{sec}')
miss = sorted(set(miss))
print('\n'.join(miss) if miss else 'TOUT EST TRADUIT')
print(f'{len(miss)} manquant(s)')
sys.exit(1 if miss else 0)
