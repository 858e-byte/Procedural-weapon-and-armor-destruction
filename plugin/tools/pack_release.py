r"""Procedural Armor Destruction - the public archives (0.18.0): a FOMOD (damage profile, fine marks for Community Shaders) and the
sources (GPL-3). Everything is checked before the zips are written: every file the installer names is there, no path of the
author's computer is left anywhere.  py pack_release.py   ->  dist\public"""
import os
import re
import shutil
import sys
import xml.etree.ElementTree as ET
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VER = re.search(r'set_version\("([\d.]+)"\)', open(os.path.join(ROOT, 'xmake.lua'), encoding='utf-8').read()).group(1)
NAME = 'Procedural Weapon and Armor Destruction'
OUT = os.path.join(ROOT, 'dist', 'public')
PLUG = os.path.join(ROOT, 'data', 'SKSE', 'Plugins')
P = 'ProceduralArmorDestruction'
# the author's folders, never in an archive: read from this computer, never written here
ME = tuple(re.escape(x.encode()) for x in (os.path.basename(os.path.expanduser('~')), os.path.splitdrive(ROOT)[1].replace('\\', '/').strip('/').split('/')[0]))


def ini(**change):
    """the INI with other values; key = Section__Key"""
    t = open(os.path.join(PLUG, P + '.ini'), encoding='utf-8-sig').read().replace('\r\n', '\n')
    for k, v in change.items():
        sec, key = k.split('__')
        a = t.index(f'\n[{sec}]\n') + 1
        b = t.find('\n[', a)
        b = len(t) if b < 0 else b
        body, n = re.subn(rf'(?m)^{key}=.*$', f'{key}={v:g}' if not isinstance(v, str) else f'{key}={v}', t[a:b])
        assert n == 1, (sec, key, n)
        t = t[:a] + body + t[b:]
    return t.replace('\n', '\r\n').encode('utf-8')


def wear(m):
    base = dict(fBodyPerHit=4, fHeadPerHit=10, fHandsPerHit=7, fFeetPerHit=7, fOtherPerHit=6, fShieldPerBlock=6)
    d = {'Pieces__' + k: v * m for k, v in base.items()}
    d['Break__fZoneDamagePerHit'] = 25 * m
    return d


QUIET = {'General__bDebugLog': '0'}
PROFILES = [  # the same values as the menu's profiles (Settings.h ApplyProfile)
    ('Balanced', 'The author\'s settings. Armour lasts several fights; pieces come off after about five blows on the same place.', {}),
    ('Light', 'Armour wears down half as fast and the cuirass never goes past "damaged".',
     {**wear(0.5), 'Protection__fBareDamageMult': 1.1, 'Protection__fWornProtectionLoss': 0.1, 'Tears__fFrom': 60, 'Chips__fEvery': 35, 'Pieces__bDestroyBody': '0', 'Local__fToughness': 1.6}),
    ('Brutal', 'Armour wears down much faster, plates give sooner.',
     {**wear(1.6), 'Protection__fBareDamageMult': 1.4, 'Protection__fWornProtectionLoss': 0.3, 'Tears__fFrom': 25, 'Chips__fEvery': 15, 'Local__fToughness': 0.6}),
    ('Modest computer', 'Balanced damage; fewer enemies shown damaged at once, closer, and fewer marks remembered.',
     {'Break__fCutDistance': 1200, 'Break__iMaxCutActors': '5', 'Break__fFrameBudgetMs': 2, 'Dents__iMaxDents': '12', 'Local__iMaxBlows': '24'}),
]


def installer():
    esc = lambda s: s.replace('&', '&amp;').replace('<', '&lt;').replace('"', '&quot;')
    prof = ''.join(f'''
            <plugin name="{esc(n)}">
              <description>{esc(d)} Everything can be changed later in the game (SKSE Menu Framework) or in the INI.</description>
              <files><file source="profiles\\{n}\\{P}.ini" destination="SKSE\\Plugins\\{P}.ini" priority="0"/></files>
              <typeDescriptor><type name="{'Recommended' if i == 0 else 'Optional'}"/></typeDescriptor>
            </plugin>''' for i, (n, d, _) in enumerate(PROFILES))
    return f'''<?xml version="1.0" encoding="utf-8"?>
<config xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="http://qconsulting.ca/fo3/ModConfig5.0.xsd">
  <moduleName>{NAME}</moduleName>
  <requiredInstallFiles>
    <folder source="core" destination="" priority="0"/>
  </requiredInstallFiles>
  <installSteps order="Explicit">
    <installStep name="Damage">
      <optionalFileGroups order="Explicit">
        <group name="How fast armour breaks" type="SelectExactlyOne">
          <plugins order="Explicit">{prof}
          </plugins>
        </group>
      </optionalFileGroups>
    </installStep>
    <installStep name="Extras">
      <optionalFileGroups order="Explicit">
        <group name="Optional" type="SelectAny">
          <plugins order="Explicit">
            <plugin name="Blacksmith dialogue and repair kit">
              <description>Adds one small plugin, ProceduralArmorDestruction.esp, flagged ESL (it takes no slot in your load order): a line of dialogue to have a blacksmith mend your armour for gold, lips that move when people comment on it (with the optional voice pack), and a Field Repair Kit made at a forge (3 iron ingots, 1 leather, 2 leather strips, 1 firewood). Click it in the inventory and put it down, or drop it, then activate it: you kneel before a small anvil and mend all your armour and weapons (one iron ingot and one leather strips each time). Its animations need Open Animation Replacer. Without it, the mod has no plugin file at all.</description>
              <files><file source="extras\\ProceduralArmorDestruction.esp" destination="ProceduralArmorDestruction.esp" priority="0"/><file source="extras\\ProceduralArmorDestruction.seq" destination="SEQ\\ProceduralArmorDestruction.seq" priority="0"/><folder source="extras\\kit" destination="" priority="0"/></files>
              <typeDescriptor><type name="Optional"/></typeDescriptor>
            </plugin>
          </plugins>
        </group>
      </optionalFileGroups>
    </installStep>
    <installStep name="Community Shaders">
      <optionalFileGroups order="Explicit">
        <group name="Optional" type="SelectAny">
          <plugins order="Explicit">
            <plugin name="Fine marks: scratches, rust, soot">
              <description>Only with Community Shaders. Dents, holes, broken plates and burns do not need it. After installing or updating, clear Community Shaders' shader cache once (its menu, or delete Data\\ShaderCache), then restart the game.</description>
              <files><folder source="communityshaders" destination="" priority="0"/></files>
              <typeDescriptor>
                <dependencyType>
                  <defaultType name="Optional"/>
                  <patterns>
                    <pattern>
                      <dependencies operator="And"><fileDependency file="SKSE\\Plugins\\CommunityShaders.dll" state="Active"/></dependencies>
                      <type name="Recommended"/>
                    </pattern>
                  </patterns>
                </dependencyType>
              </typeDescriptor>
            </plugin>
          </plugins>
        </group>
      </optionalFileGroups>
    </installStep>
  </installSteps>
</config>
'''


def main():
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)
    read = lambda *p: open(os.path.join(ROOT, *p), 'rb').read()
    f = {}
    # the compiler writes the place of a source file in the DLL (for the log's lines): shortened, same size, nothing else changed
    dll = read('build', 'windows', 'x64', 'release', P + '.dll')
    long_ = re.compile(rb'[A-Z]:[\\/]' + ME[1] + rb'[\\/][\x20-\x7e]*?(src[\\/][\x20-\x7e]+)')
    f['core/SKSE/Plugins/' + P + '.dll'] = long_.sub(lambda m: m.group(1).ljust(len(m.group(0)), b'\0'), dll)
    for n in ('_FRENCH.ini', '_Materials.ini', '_Spells.ini', '_Lines.tsv'):
        f[f'core/SKSE/Plugins/{P}{n}'] = read('data', 'SKSE', 'Plugins', P + n)
    for n in ('LICENSE.txt', 'THIRD_PARTY.txt'):
        f[f'core/Docs/{NAME}/{n}'] = read(n)
    for n, _, change in PROFILES:
        f[f'profiles/{n}/{P}.ini'] = ini(**QUIET, **change)
    f['communityshaders/Shaders/PAD/Wear.hlsli'] = read('shaders', 'PAD', 'Wear.hlsli')
    f['extras/ProceduralArmorDestruction.esp'] = read('data', 'ProceduralArmorDestruction.esp')  # 0.30.0: the dialogue, the repair kit (tools\make_powder_esp.py)
    for d in ('meshes', 'textures'):  # 0.35.0: the field repair kit: models, pictures, animations
        for at, _, names in os.walk(os.path.join(ROOT, 'data', d)):
            for n in names:
                rel = os.path.relpath(os.path.join(at, n), os.path.join(ROOT, 'data'))
                f['extras/kit/' + rel.replace(os.sep, '/')] = read('data', rel)
    f['extras/ProceduralArmorDestruction.seq'] = read('data', 'SEQ', 'ProceduralArmorDestruction.seq')
    f['fomod/ModuleConfig.xml'] = installer().encode('utf-8')
    f['fomod/info.xml'] = f'''<?xml version="1.0" encoding="utf-8"?>
<fomod>
  <Name>{NAME}</Name>
  <Author>nozarashi001</Author>
  <Version>{VER}</Version>
  <Description>Armour, shields and weapons dent, crack and break where the blows land. Any armour, no patch.</Description>
</fomod>
'''.encode('utf-8')

    src = {}
    for top in ('src', 'shaders', 'tools', 'data', 'kit'):
        for d, dirs, names in os.walk(os.path.join(ROOT, top)):
            dirs[:] = [x for x in dirs if x != '__pycache__']
            for n in names:
                p = os.path.join(d, n)
                if n.endswith(('.pyc', '.exe', '.obj', '.pdb', '.ps1', 'doc_check.py')):
                    continue  # the scripts of the author's own computer
                src['plugin/' + os.path.relpath(p, ROOT).replace('\\', '/')] = open(p, 'rb').read()
    for n in ('xmake.lua', 'build.cmd', 'LICENSE.txt', 'THIRD_PARTY.txt'):
        src['plugin/' + n] = read(n)
    for lib in ('SKSEMenuFramework', 'CoreImpactFramework', 'SkyPromptAPI', 'ArmourZonesAPI'):
        base = os.path.join(ROOT, '..', 'extern', lib)
        for d, _, names in os.walk(base):
            for n in names:
                p = os.path.join(d, n)
                src[f'extern/{lib}/' + os.path.relpath(p, base).replace('\\', '/')] = open(p, 'rb').read()
    # the author's folders out of the sources (the toolchain's place is given by PAD_TOOLCHAIN)
    swaps = [(rb'H:(\\|/|\\\\)' + ME[1] + rb'(\\|/|\\\\)CLAUDE(\\|/|\\\\)MODS-STUDY', b'C:\\\\skyrim-dev'), (rb'H:(\\|/|\\\\)' + ME[1] + rb'(\\|/|\\\\)CLAUDE', b'C:\\\\skyrim-dev'), (rb'C:(\\|/|\\\\)Users(\\|/|\\\\)' + ME[0], b'%USERPROFILE%')]
    for files in (src,):
        for k, b in files.items():
            for a, c in swaps:
                b = re.sub(a, c, b, flags=re.I)
            files[k] = b
    me = re.compile(ME[0] + rb'|[\\/]' + ME[1] + rb'[\\/]', re.I)
    bad = [k for files in (f, src) for k, b in files.items() if me.search(b)]
    assert not bad, ('a path of the author left in', bad)
    # every file the installer names is in the archive
    tree = ET.fromstring(f['fomod/ModuleConfig.xml'])
    for e in tree.iter():
        if e.tag in ('file', 'folder'):
            s = e.get('source').replace('\\', '/')
            assert any(k == s or k.startswith(s + '/') for k in f), ('missing', s)
    out = []
    for name, files in ((f'{NAME} {VER}.zip', f), (f'{NAME} {VER} - Source.zip', src)):
        p = os.path.join(OUT, name)
        with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for k in sorted(files):
                z.writestr(k, files[k])
        assert zipfile.ZipFile(p).testzip() is None
        out.append(f'{p}  {os.path.getsize(p) // 1024} KB, {len(files)} files')
    print('\n'.join(out))
    print('ALL OK')


if __name__ == '__main__':
    sys.exit(main())
