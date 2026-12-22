r"""Procedural Armor Destruction - writes the optional plugin of the repair powder (0.30.0): ProceduralArmorDestruction.esp,
flagged ESL (it takes no slot in the load order), master Skyrim.esm. Two records:
  0x800 ALCH  PAD_RepairPowder  "Repair Powder": used from the inventory, the DLL mends everything the player carries
              (one harmless effect, Restore Health 1, so the game lets it be used; the drink sound of potions)
  0x801 COBJ  PAD_RepairPowderRecipe: at a forge, 1 iron ingot + 1 leather strips + 1 bone meal -> 2 powders
and the dialogue (0.30.1, his wish: no key, G is Bonds of Skyrim's), on the model of a plugin of his that works in game:
  0x802 QUST  PAD_Talk, start game enabled (hence SEQ\\ProceduralArmorDestruction.seq, written too)
  0x803 GLOB  PAD_SmithPrice (0: nothing to mend), 0x804 GLOB PAD_SmithEnough (1: the player has the gold): set by the DLL
  0x805 DLBR, 0x806 DIAL  the player's line to a blacksmith (the DLL writes its text, price included), 0x807 to 0x809 INFO the answers
  0x80A GLOB  PAD_Line: the number of the line to say, set by the DLL just before
  0x810+s DIAL, 0x860+s DLBR  one topic for each situation (src\\ReactCore.h kNames, in its order); 0x8B0+n INFO its lines (0.31.0), of
              data\\SKSE\\Plugins\\ProceduralArmorDestruction_Lines.tsv, each said when PAD_Line is its number n (ReactCore.h NumberOf:
              never changes, so the voice files keep their names). Said by the DLL (ObjectReference.Say): lips move. 1 675 lines: one
              topic each, as before the 0.31.0, would not fit in an ESL (2 048 records)
  0xFF0 ARMA, 0xFF1 ARMO  PAD_UnderBodyAA / PAD_UnderBody (0.32.0, the "equipped body" way of bOwnBody, as Kagura Style Armor Break does):
              a non-playable, weightless item on slot 61 whose addon is the game's naked body: the game attaches it under a broken
              armour, with RaceMenu's shape and the body physics of the skeleton. Its races, skin textures and models are set by the DLL
              at load (UnderLay.cpp); the ids stay far from the lines' (0x8B0+n)
The field repair kit (0.35.0) takes the powder's place: 0x800 is now "Field Repair Kit" (the powders of a saved game become kits), 0x801 its recipe:
  0x80B to 0x80D ANIO  what the right hand holds: PAD_KitHammer, PAD_KitAwl, PAD_KitStone (named by the clips of kit\\gestures.py)
  0x80E, 0x80F, 0xFF2 to 0xFF4 STAT  the kit laid out, and what lies on its anvil: plate, shield, blade, hide
  0xFF5 STAT  PAD_KitOwn: the DLL gives it the model of the player's own piece (only to be looked at)
  0xFF6 to 0xFF8 MGEF, 0xFF9 to 0xFFB SPEL  the marker of each gesture, read by Open Animation Replacer (as in Laundry Day, seen working in game)
0.36.0 (his wish: the kit is a thing one lays on the ground and activates, as the machines of his Laundry Day, not food):
  0xFFC MISC  PAD_KitItem "Field Repair Kit": what the forge makes; dropped, the DLL lays the kit before the player
  0xFFD ACTI  PAD_KitGround: the kit on the ground; activated, the DLL asks: mend, move, take back
  0x800 ALCH stays for the games that hold some: the DLL turns each one into 0xFFC
The form ids of Skyrim.esm were checked by work\v030\esm_check.py (18/12). Written again and read back to check.
Usage: py make_powder_esp.py [out.esp]   (default: plugin\data\ProceduralArmorDestruction.esp)
SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1].endswith('.esp') else os.path.join(ROOT, 'data', 'ProceduralArmorDestruction.esp')
FORM_VERSION = 44  # Skyrim Special Edition
OWN = 0x01000000   # our records: the index after our one master

INGOT_IRON, LEATHER_STRIPS, BONE_MEAL = 0x0005ACE4, 0x000800E4, 0x00034CDD
CRAFTING_FORGE = 0x00088105
ALCH_RESTORE_HEALTH = 0x0003EB15
ITM_POTION_USE = 0x000B6435
POWDER, RECIPE = OWN | 0x800, OWN | 0x801
KIT_ITEM, KIT_GROUND, VENDOR_TOOL = OWN | 0xFFC, OWN | 0xFFD, 0x000914EE
LEATHER, FIREWOOD = 0x000DB5D2, 0x0006F993
EITHER_HAND = 0x00013F44
MESHES = 'ProceduralArmorDestruction\\'
HELD = [(OWN | 0x80B, 'PAD_KitHammer', 'hammer'), (OWN | 0x80C, 'PAD_KitAwl', 'awl'), (OWN | 0x80D, 'PAD_KitStone', 'whetstone')]
LAID = [(OWN | 0x80E, 'PAD_Kit', 'kit', (-46, -20, 0, 36, 29, 23)), (OWN | 0x80F, 'PAD_KitPlate', 'plate', (-11, -8, -3, 11, 8, 2)), (OWN | 0xFF2, 'PAD_KitShield', 'shield', (-22, -22, -1, 22, 22, 4)),
        (OWN | 0xFF3, 'PAD_KitBlade', 'blade', (-25, -6, -2, 31, 6, 2)), (OWN | 0xFF4, 'PAD_KitHide', 'hide', (-15, -11, -8, 15, 11, 2)), (OWN | 0xFF5, 'PAD_KitOwn', 'plate', (-40, -40, -10, 40, 40, 40))]
MARKERS = [(OWN | 0xFF6 + i, OWN | 0xFF9 + i, n) for i, n in enumerate(('PAD_MarkHammer', 'PAD_MarkAwl', 'PAD_MarkStone'))]
# the DATA of a hidden script effect, constant, on oneself, as Laundry Day's markers (LaundryDay.esp 0x803)
MARKER_DATA = bytes.fromhex('128c00040000000000000000ffffffffffffffff' + '00' * 44 + '01000000ffffffff00000000000000000100000000000000ffffffff' + '00' * 60)
assert len(MARKER_DATA) == 152


def sub(tag, payload):
    return tag + struct.pack('<H', len(payload)) + payload


def z(s):
    return s.encode('cp1252') + b'\0'


def record(tag, form_id, subs, flags=0):
    body = b''.join(subs)
    return tag + struct.pack('<IIIHHHH', len(body), flags, form_id, 0, 0, FORM_VERSION, 0) + body


def group(label, records):
    body = b''.join(records)
    return b'GRUP' + struct.pack('<I4siHHI', 24 + len(body), label, 0, 0, 0, 0) + body


SMITHS, SMITH_TRAINERS = 0x0005091D, 0x000E3A50  # JobBlacksmithFaction, JobTrainerSmithingFaction (as Wear.cpp IsSmith)
QUEST, PRICE, ENOUGH, SMITH_BRANCH, SMITH_TOPIC, SMITH_INFO = (OWN | x for x in (0x802, 0x803, 0x804, 0x805, 0x806, 0x807))
LINE = OWN | 0x80A
TOPICS, BRANCHES, INFOS = OWN | 0x810, OWN | 0x860, OWN | 0x8B0
UNDER_AA, UNDER = OWN | 0xFF0, OWN | 0xFF1  # 0.32.0
DEFAULT_RACE = 0x00000019
SLOT_61 = 1 << 31
LINES = os.path.join(ROOT, 'data', 'SKSE', 'Plugins', 'ProceduralArmorDestruction_Lines.tsv')
SMITH_LINES = [  # key (voice list), text, the player has the gold
    ('smith_ok_1', "Hand it over. It'll be good as new.", 1),
    ('smith_ok_2', 'Aye, I can put that right. Give me a moment.', 1),
    ('smith_poor_1', "Come back when you've got the coin for it.", 0),
]


def situations():
    core = open(os.path.join(ROOT, 'src', 'ReactCore.h'), encoding='utf-8').read()
    out = re.findall(r'"(\w+)"', core[core.index('kNames{'):core.index('enum Role')])
    assert 0 < len(out) <= BRANCHES - TOPICS and len(set(out)) == len(out)
    return out


def number(line_id):
    """as ReactCore.h NumberOf"""
    return {'r': -1, 'p': 29, 'a': 479, 'b': 1479}[line_id[0]] + int(line_id[1:])


def reactions():
    """[(id, number, situation's index, English)] of every line"""
    names, out = situations(), []
    for row in open(LINES, encoding='utf-8-sig').read().splitlines():
        if row and not row.startswith('#'):
            c = row.split('\t')
            out.append((c[0], number(c[0]), names.index(c[1]), c[5]))
    numbers = [n for _, n, _, _ in out]
    assert len(set(numbers)) == len(numbers) and 0 <= min(numbers) and INFOS + max(numbers) < UNDER_AA
    return out


def foe_lines():
    """the ids of what only an enemy says (0.34.0): the voice pack has voices of its own for them"""
    rows = [r.split('\t') for r in open(LINES, encoding='utf-8-sig').read().splitlines() if r and not r.startswith('#')]
    return {c[0] for c in rows if c[1].startswith('Enemy') or {'foe', 'bandit'} & set(c[4].split(','))}


def u32(x):
    return struct.pack('<I', x)


def condition(function, value, param=0, kind=0x00):
    """kind: 0x00 ==, 0x40 >, +1: OR with the next"""
    return sub(b'CTDA', struct.pack('<B3xfHHIIIIi', kind, value, function, 0, param, 0, 0, 0, -1))


IN_FACTION, GLOBAL_VALUE, IN_DIALOGUE = 71, 74, 249


def topic(form_id, name, text, branch, infos):
    """a topic and the group of its answers"""
    dial = record(b'DIAL', form_id, [
        sub(b'EDID', z(name)), sub(b'FULL', z(text)), sub(b'PNAM', struct.pack('<f', 50.0)), sub(b'BNAM', u32(branch)), sub(b'QNAM', u32(QUEST)),
        sub(b'DATA', u32(0)), sub(b'SNAM', b'CUST'), sub(b'TIFC', u32(len(infos)))])
    body = b''.join(infos)
    return dial + b'GRUP' + struct.pack('<IIiHHI', 24 + len(body), form_id, 7, 0, 0, 0) + body


def answer(form_id, text, conditions):
    return record(b'INFO', form_id, [
        sub(b'ENAM', u32(2)),  # random among those that fit
        sub(b'CNAM', b'\0'), sub(b'TRDT', struct.pack('<6I', 0, 0, 0, 1, 0, 0)), sub(b'NAM1', z(text)), sub(b'NAM2', b'\0'), sub(b'NAM3', b'\0'), *conditions])


def branch(form_id, name, start):
    return record(b'DLBR', form_id, [sub(b'EDID', z(name)), sub(b'QNAM', u32(QUEST)), sub(b'TNAM', u32(0)), sub(b'DNAM', u32(1)), sub(b'SNAM', u32(start))])


def voice_files():
    """key -> the voice file the game looks for (quest_topic_INFO_1; the two names are cut together at 25 characters)"""
    def name(topic_name, info):
        q, n = 'pad_talk', topic_name.lower()
        if len(q) + len(n) > 25:
            n = n[:25 - len(q[:10])]
        return f'{q}_{n}_{info & 0xFFFFFF:08x}_1.fuz'
    out = {k: name('PAD_SmithAsk', SMITH_INFO + i) for i, (k, _, _) in enumerate(SMITH_LINES)}
    out.update({k: name(f'PAD_S{s:02d}', INFOS + n) for k, n, s, _ in reactions()})
    return out


def build():
    powder = record(b'ALCH', POWDER, [
        sub(b'EDID', z('PAD_RepairPowder')),  # the name of the 0.30.0, kept
        sub(b'OBND', struct.pack('<6h', -21, -9, -8, 27, 9, 8)),
        sub(b'FULL', z('Field Repair Kit (old)')),
        sub(b'MODL', z(MESHES + 'roll.nif')),
        sub(b'DATA', struct.pack('<f', 5.0)),
        # value, flags (1: no auto-calc), addiction, addiction chance, use sound
        sub(b'ENIT', struct.pack('<iIIfI', 60, 0x1, 0, 0.0, 0)),
        sub(b'EFID', struct.pack('<I', ALCH_RESTORE_HEALTH)),
        sub(b'EFIT', struct.pack('<fII', 1.0, 0, 0)),
    ])
    recipe = record(b'COBJ', RECIPE, [
        sub(b'EDID', z('PAD_RepairPowderRecipe')),
        sub(b'COCT', struct.pack('<I', 4)),
        sub(b'CNTO', struct.pack('<II', INGOT_IRON, 3)),
        sub(b'CNTO', struct.pack('<II', LEATHER, 1)),
        sub(b'CNTO', struct.pack('<II', LEATHER_STRIPS, 2)),
        sub(b'CNTO', struct.pack('<II', FIREWOOD, 1)),
        sub(b'CNAM', struct.pack('<I', KIT_ITEM)),
        sub(b'BNAM', struct.pack('<I', CRAFTING_FORGE)),
        sub(b'NAM1', struct.pack('<H', 1)),
    ])
    kit_item = record(b'MISC', KIT_ITEM, [
        sub(b'EDID', z('PAD_KitItem')), sub(b'OBND', struct.pack('<6h', -21, -9, -8, 27, 9, 8)), sub(b'FULL', z('Field Repair Kit')), sub(b'MODL', z(MESHES + 'roll.nif')),
        sub(b'KSIZ', u32(1)), sub(b'KWDA', u32(VENDOR_TOOL)), sub(b'DATA', struct.pack('<If', 60, 5.0))])
    kit_ground = record(b'ACTI', KIT_GROUND, [
        sub(b'EDID', z('PAD_KitGround')), sub(b'OBND', struct.pack('<6h', -46, -20, 0, 36, 29, 23)), sub(b'FULL', z('Field Repair Kit')), sub(b'MODL', z(MESHES + 'kit.nif')),
        sub(b'PNAM', bytes(4)), sub(b'RNAM', z('Use')), sub(b'FNAM', bytes(2))])
    lines = reactions()
    globals_ = [record(b'GLOB', i, [sub(b'EDID', z(n)), sub(b'FNAM', b'f'), sub(b'FLTV', struct.pack('<f', 0.0))]) for i, n in ((PRICE, 'PAD_SmithPrice'), (ENOUGH, 'PAD_SmithEnough'), (LINE, 'PAD_Line'))]
    quest = record(b'QUST', QUEST, [sub(b'EDID', z('PAD_Talk')), sub(b'FULL', z('Procedural Armor Destruction')), sub(b'DNAM', bytes.fromhex('010037ff0000000000000000')), sub(b'NEXT', b'')])
    smith = [condition(IN_FACTION, 1, SMITHS, 0x01), condition(IN_FACTION, 1, SMITH_TRAINERS), condition(GLOBAL_VALUE, 0, PRICE, 0x40)]
    topics = [topic(SMITH_TOPIC, 'PAD_SmithAsk', 'Can you mend my armour?', SMITH_BRANCH,
                    [answer(SMITH_INFO + i, x, smith + [condition(GLOBAL_VALUE, rich, ENOUGH)]) for i, (_, x, rich) in enumerate(SMITH_LINES)])]
    names = situations()
    topics += [topic(TOPICS + s, f'PAD_S{s:02d}', '', BRANCHES + s, [answer(INFOS + n, x, [condition(IN_DIALOGUE, 0), condition(GLOBAL_VALUE, n, LINE)]) for _, n, at, x in lines if at == s])
               for s in range(len(names))]
    branches = [branch(SMITH_BRANCH, 'PAD_SmithBranch', SMITH_TOPIC)] + [branch(BRANCHES + s, f'PAD_S{s:02d}Branch', TOPICS + s) for s in range(len(names))]
    # 0.32.0: the body put on under a broken armour (the DLL sets its races, textures and models)
    under_aa = record(b'ARMA', UNDER_AA, [
        sub(b'EDID', z('PAD_UnderBodyAA')),
        sub(b'BOD2', struct.pack('<II', SLOT_61, 2)),  # slot 61, clothing
        sub(b'RNAM', u32(DEFAULT_RACE)),
        sub(b'DNAM', struct.pack('<BBBBHBBf', 0, 0, 2, 2, 0, 0, 0, 0.0)),  # priorities, weight slider on (male, female)
        sub(b'MOD2', z('Actors\\Character\\Character Assets\\MaleBody_1.nif')),
        sub(b'MOD3', z('Actors\\Character\\Character Assets\\FemaleBody_1.nif')),
    ])
    under = record(b'ARMO', UNDER, [
        sub(b'EDID', z('PAD_UnderBody')),
        sub(b'OBND', struct.pack('<6h', 0, 0, 0, 0, 0, 0)),
        sub(b'BOD2', struct.pack('<II', SLOT_61, 2)),
        sub(b'RNAM', u32(DEFAULT_RACE)),
        sub(b'MODL', u32(UNDER_AA)),
        sub(b'DATA', struct.pack('<if', 0, 0.0)),
        sub(b'DNAM', struct.pack('<i', 0)),
    ], flags=0x4)  # non-playable
    # 0.35.0: the kit
    held = [record(b'ANIO', i, [sub(b'EDID', z(n)), sub(b'MODL', z(MESHES + m + '.nif')), sub(b'BNAM', z('AnimObjectUnequip'))]) for i, n, m in HELD]
    laid = [record(b'STAT', i, [sub(b'EDID', z(n)), sub(b'OBND', struct.pack('<6h', *b)), sub(b'MODL', z(MESHES + m + '.nif')), sub(b'DNAM', struct.pack('<fI', 90.0, 0))]) for i, n, m, b in LAID]
    effects = [record(b'MGEF', e, [sub(b'EDID', z(n)), sub(b'FULL', z('Repair')), sub(b'DATA', MARKER_DATA)]) for e, _, n in MARKERS]
    spells = [record(b'SPEL', s, [
        sub(b'EDID', z(n + 'Spell')), sub(b'OBND', bytes(12)), sub(b'FULL', z('Repair')), sub(b'ETYP', u32(EITHER_HAND)), sub(b'DESC', b'\0'),
        sub(b'SPIT', bytes.fromhex('000000000100200000000000000000000100000000000000000000000000000000000000')), sub(b'EFID', u32(e)), sub(b'EFIT', struct.pack('<fII', 0.0, 0, 120))]) for e, s, n in MARKERS]
    count = 4 + len(held + laid + effects + spells) + len(globals_) + 1 + 2 * len(topics) + len(branches) + len(SMITH_LINES) + len(lines) - len(topics) + 2  # every record but TES4
    groups = group(b'GLOB', globals_) + group(b'ALCH', [powder]) + group(b'DIAL', topics) + group(b'QUST', [quest]) + group(b'COBJ', [recipe]) + group(b'DLBR', branches)
    groups += group(b'ARMO', [under]) + group(b'ARMA', [under_aa]) + group(b'MGEF', effects) + group(b'SPEL', spells) + group(b'STAT', laid) + group(b'ANIO', held) + group(b'MISC', [kit_item]) + group(b'ACTI', [kit_ground])
    count += groups.count(b'GRUP')  # and every group
    header = record(b'TES4', 0, [
        sub(b'HEDR', struct.pack('<fiI', 1.71, count, 0xFFE)),
        sub(b'CNAM', z('Procedural Armor Destruction')),
        sub(b'SNAM', z('Field repair kit, a line to blacksmiths and spoken reactions for Procedural Weapon and Armor Destruction')),
        sub(b'MAST', z('Skyrim.esm')),
        sub(b'DATA', struct.pack('<Q', 0)),
    ], flags=0x200)  # ESL
    return header + groups


def read_back(data):
    """every record and field, as a check that the file holds together"""
    out = []

    def walk(p, end, label):
        while p < end:
            tag = data[p:p + 4]
            size = struct.unpack_from('<I', data, p + 4)[0]
            if tag == b'GRUP':
                kind = struct.unpack_from('<i', data, p + 12)[0]
                walk(p + 24, p + size, data[p + 8:p + 12].decode() if kind == 0 else label)
                p += size
                continue
            flags, form_id = struct.unpack_from('<II', data, p + 8)
            fields, f, stop = [], p + 24, p + 24 + size
            while f < stop:
                n = struct.unpack_from('<H', data, f + 4)[0]
                fields.append((data[f:f + 4].decode(), n))
                f += 6 + n
            assert f == stop, (tag, 'fields overrun')
            out.append((label, tag.decode(), f'{form_id:08X}' if form_id else f'flags {flags:#x}', fields))
            p = stop
        assert p == end, (label, 'group size')

    walk(0, len(data), '')
    ids = [x[2] for x in out[1:]]
    assert len(ids) == len(set(ids)), 'a form id twice'
    assert all(0x800 <= int(i, 16) & 0xFFFFFF <= 0xFFF for i in ids), 'a number an ESL cannot have'
    said = struct.unpack_from('<i', data, 24 + 6 + 4)[0]
    assert said == len(out) - 1 + data.count(b'GRUP'), ('records and groups', said, len(out) - 1 + data.count(b'GRUP'))
    return out


def main():
    data = build()
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'wb') as f:
        f.write(data)
    seq = os.path.join(os.path.dirname(OUT), 'SEQ', 'ProceduralArmorDestruction.seq')  # quests that start with the game
    os.makedirs(os.path.dirname(seq), exist_ok=True)
    with open(seq, 'wb') as f:
        f.write(u32(QUEST))
    from collections import Counter
    back = read_back(open(OUT, 'rb').read())
    print(Counter(x[1] for x in back))
    if '-v' in sys.argv:
        for line in back:
            print(*line)
    print(f'{OUT}: {len(data)} bytes')


if __name__ == '__main__':
    main()
