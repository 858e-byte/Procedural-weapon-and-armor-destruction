# Procedural Armor Destruction - before/after pictures of base-game armours (meshes read from the BSA by bsa_read.py
# into plugin\work\vanilla), into plugin\work\preview\jeu_*.png. Blender in the background; nothing is written but the pictures.
$ErrorActionPreference = 'Stop'
$v = Join-Path $PSScriptRoot '..\work\vanilla\meshes\armor'
$o = Join-Path $PSScriptRoot '..\work\preview'
New-Item -ItemType Directory -Force $o | Out-Null
$blender = 'H:\blender5.2.2\blender.exe'
$script = Join-Path $PSScriptRoot 'preview_blender.py'
$sets = [ordered]@{
    'jeu_fer_homme'     = @("$v\iron\male\cuirassheavy_1.nif", "$v\iron\male\gauntlets_1.nif", "$v\iron\male\boots_1.nif")
    'jeu_acier_homme'   = @("$v\steel\cuirass_1.nif", "$v\steel\gauntlets_1.nif", "$v\steel\boots_1.nif")
    'jeu_bandit'        = @("$v\bandit\bodym_1.nif")
    'jeu_imperial'      = @("$v\imperial\m\cuirassheavy_1.nif")
    'jeu_sombrage'      = @("$v\stormcloaks\cuirassm_1.nif")
    'jeu_voleurs'       = @("$v\thievesguild\m\torso_1.nif")
}
foreach ($k in $sets.Keys) {
    $files = @($sets[$k] | Where-Object { Test-Path $_ })
    if (-not $files) { "$k : no file"; continue }
    & $blender -b --factory-startup --python $script -- (Join-Path $o "$k.png") @files 2>&1 |
        Select-String -Pattern 'tris|no separate|Error|Traceback' | ForEach-Object { "$k : $_" }
}
