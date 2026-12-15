r"""Procedural Armor Destruction - the test list (LISTE_DE_TESTS.md) as a page to tick: good / failed, a word beside each, kept in the
browser, and a button that copies the answers. One file, nothing loaded from outside.  py test_page.py -> LISTE_DE_TESTS.html"""
import html
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MD = open(os.path.join(ROOT, 'LISTE_DE_TESTS.md'), encoding='utf-8').read()
VER = re.search(r'^# .*?(\d+\.\d+\.\d+)', MD).group(1)


def inline(s):
    s = html.escape(s, quote=False)
    s = re.sub(r'\*\*(.+?)\*\*', r'<b>\1</b>', s)
    return re.sub(r'`(.+?)`', r'<code>\1</code>', s)


parts, ids = [], []
for block in re.split(r'(?m)^## ', MD)[1:]:
    title, _, body = block.partition('\n')
    rows = re.findall(r'(?m)^- \[ \] (.+)$', body)
    if not rows:
        continue
    num = title.split('.')[0]
    note = ' '.join(l for l in body.split('\n') if l.strip() and not l.startswith(('- [', '|', '#')))
    out = []
    for k, r in enumerate(rows, 1):
        m = re.match(r'\*\*(\d+\.\d+b?)(?: ([^*]+))?\*\*\s*:?\s*(.*)', r)
        i = m.group(1) if m else f'{num}.{k}'
        text = ((f'**{m.group(2)}** : ' if m.group(2) else '') + m.group(3)) if m else r
        ids.append(i)
        if num == '0':
            out.append(f'<li data-id="{i}"><label class="do"><input type="checkbox" data-v="fait"> <span>{inline(text)}</span></label></li>')
            continue
        out.append(f'<li data-id="{i}"><p><span class="n">{i}</span> {inline(text)}</p><div class="a" role="group" aria-label="Test {i}">'
                   f'<label><input type="checkbox" data-v="bon"> Bon</label><label><input type="checkbox" data-v="raté"> Raté</label>'
                   f'<input type="text" placeholder="Un mot (facultatif)" aria-label="Remarque pour le test {i}"></div></li>')
    parts.append(f'<section><h2>{inline(title)} <small></small></h2>{f"<p class=intro>{inline(note)}</p>" if note else ""}<ul>{"".join(out)}</ul></section>')
assert len(ids) == len(set(ids)), 'two tests with the same number'

PAGE = f'''<!DOCTYPE html>
<html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Liste de tests {VER}</title>
<style>
:root{{--bg:#f6f5f2;--card:#fff;--ink:#23211e;--soft:#6a655d;--line:#ddd8cf;--good:#2f7d4f;--bad:#b3402e;--mark:#8a5a1f}}
@media(prefers-color-scheme:dark){{:root{{--bg:#1b1a18;--card:#262421;--ink:#ece8e1;--soft:#a8a196;--line:#3b3833;--good:#63b986;--bad:#e5796a;--mark:#d9a562}}}}
*{{box-sizing:border-box}}body{{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,"Segoe UI",sans-serif}}
header{{position:sticky;top:0;background:var(--bg);border-bottom:1px solid var(--line);z-index:1}}
.in,main{{max-width:820px;margin:auto;padding:14px 18px}}.in{{display:flex;flex-wrap:wrap;gap:8px 14px;align-items:center}}
h1{{font-size:20px;margin:0;flex:1 1 220px}}#sum{{color:var(--soft)}}
button{{font:inherit;padding:7px 13px;border:1px solid var(--line);border-radius:7px;background:var(--card);color:var(--ink);cursor:pointer}}
button.go{{background:var(--mark);border-color:var(--mark);color:#fff}}@media(prefers-color-scheme:dark){{button.go{{color:#1b1a18}}}}
:focus-visible{{outline:2px solid var(--mark);outline-offset:2px}}
h2{{font-size:18px;margin:26px 0 4px}}h2 small{{color:var(--soft);font-weight:400;font-size:14px}}.intro{{color:var(--soft);margin:0 0 8px}}
ul{{list-style:none;margin:0;padding:0}}li{{background:var(--card);border:1px solid var(--line);border-left-width:4px;border-radius:7px;padding:10px 13px;margin:8px 0}}
li p{{margin:0 0 8px}}.n{{font-weight:700;color:var(--mark);margin-right:4px}}li.bon,li.fait{{border-left-color:var(--good)}}li.raté{{border-left-color:var(--bad)}}
.a{{display:flex;flex-wrap:wrap;gap:8px 18px;align-items:center}}label{{cursor:pointer;display:inline-flex;gap:7px;align-items:center}}label.do{{display:flex;align-items:flex-start}}
input[type=checkbox]{{width:19px;height:19px;margin:2px 0 0;accent-color:var(--mark);flex:none}}input[type=text]{{flex:1 1 200px;min-width:0;font:inherit;padding:6px 9px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--ink)}}
code{{font-size:.9em;overflow-wrap:anywhere}}textarea{{width:100%;height:170px;font:14px/1.45 ui-monospace,Consolas,monospace;background:var(--card);color:var(--ink);border:1px solid var(--line);border-radius:7px;padding:10px}}
</style></head><body>
<header><div class="in"><h1>Liste de tests {VER}</h1><span id="sum" role="status"></span><button class="go" id="copy">Copier mes réponses</button><button id="clear">Tout effacer</button></div></header>
<main>
<p>Tes réponses restent dans ce navigateur, même si tu fermes la page. Quand tu as fini, « Copier mes réponses », puis colle-les à Claude.</p>
{"".join(parts)}
<section id="res" hidden><h2>Mes réponses</h2><textarea readonly aria-label="Mes réponses"></textarea></section>
</main>
<script>
const KEY='pad-tests-{VER}',VER={json.dumps(VER)};let S={{}};try{{S=JSON.parse(localStorage.getItem(KEY))||{{}}}}catch(e){{}}
const L=[...document.querySelectorAll('li[data-id]')];
function show(){{let g=0,b=0;L.forEach(l=>{{const s=S[l.dataset.id]||{{}};l.classList.remove('bon','raté','fait');if(s.v)l.classList.add(s.v);
l.querySelectorAll('[data-v]').forEach(c=>c.checked=c.dataset.v===s.v);const t=l.querySelector('[type=text]');if(t&&t!==document.activeElement)t.value=s.t||'';g+=s.v==='bon';b+=s.v==='raté'}});
const n=L.filter(l=>l.querySelector('[type=text]')).length;document.getElementById('sum').textContent=g+' bons, '+b+' ratés, '+(n-g-b)+' à faire';
document.querySelectorAll('section').forEach(x=>{{const a=[...x.querySelectorAll('li')],m=x.querySelector('small');if(m)m.textContent=a.filter(l=>(S[l.dataset.id]||{{}}).v).length+' / '+a.length}})}}
function save(){{try{{localStorage.setItem(KEY,JSON.stringify(S))}}catch(e){{}}show()}}
L.forEach(l=>{{const id=l.dataset.id;l.addEventListener('change',e=>{{const v=e.target.dataset.v;if(v){{S[id]={{...S[id],v:e.target.checked?v:''}};save()}}}});
l.addEventListener('input',e=>{{if(e.target.type==='text'){{S[id]={{...S[id],t:e.target.value}};save()}}}})}});
function text(){{const o=['Tests '+VER];L.forEach(l=>{{const s=S[l.dataset.id]||{{}};if(l.querySelector('[type=text]')&&(s.v||s.t))o.push(l.dataset.id+' '+(s.v||'à voir')+(s.t?' : '+s.t:''))}});
const r=L.filter(l=>l.querySelector('[type=text]')&&!(S[l.dataset.id]||{{}}).v).map(l=>l.dataset.id);if(r.length)o.push('Pas encore faits : '+r.join(', '));return o.join('\\n')}}
document.getElementById('copy').onclick=async e=>{{const r=document.getElementById('res'),t=r.querySelector('textarea');r.hidden=false;t.value=text();let ok=false;
try{{await navigator.clipboard.writeText(t.value);ok=true}}catch(x){{t.select();try{{ok=document.execCommand('copy')}}catch(y){{}}}}
e.target.textContent=ok?'Copié':'Copie le texte en bas';if(!ok)r.scrollIntoView();setTimeout(()=>e.target.textContent='Copier mes réponses',2500)}};
document.getElementById('clear').onclick=()=>{{if(confirm('Effacer toutes tes réponses ?')){{S={{}};save()}}}};show();
</script></body></html>
'''
out = os.path.join(ROOT, 'LISTE_DE_TESTS.html')
open(out, 'w', encoding='utf-8', newline='\n').write(PAGE)
print(f'{out}: {len(ids)} tests')
sys.exit(0)
