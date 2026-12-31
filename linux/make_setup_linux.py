# -*- coding: utf-8 -*-
"""make_setup_linux.py <out folder ..> - 31.12.2026: DinoCrisisME_Setup_Linux.sh = linux/setup_linux.py with the texts of the Windows setup window
(installer/Setup.cs: S("en", "ru") and the table TR) and the few lines only Linux has (NEW). One file, LF, the bits of a program."""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, 'setup_linux.py')
CS = open(os.path.join(HERE, '..', 'installer', 'Setup.cs'), encoding='utf-8-sig').read().replace('\r\n', '\n')
STR = r'"(?:[^"\\]|\\.)*"'
ORDER = ('ru', 'de', 'es', 'fr', 'pt', 'ja', 'zh', 'it', 'ar')


def un(s):
    return ''.join(json.loads(x) for x in re.findall(STR, s))


# only on Linux: ru, de, es, fr, pt, ja, zh, it, ar
NEW = {
    # the tools of the build are many here (on Windows it is one compiler)
    'installed': ['установлены', 'installiert', 'instaladas', 'installés', 'instaladas', 'インストール済み', '已安装', 'installati', 'مثبتة'],
    'installing...': ['устанавливаю…', 'werden installiert…', 'instalando…', 'installation…', 'instalando…', 'インストール中…', '正在安装…', 'installazione in corso…', 'جار التثبيت...'],
    'some are missing - setup will install them': [
        'не все установлены, установщик поставит недостающие', 'es fehlen welche - das Setup installiert sie', 'faltan algunas: el instalador las instalará',
        "il en manque - l'installateur les installera", 'faltam algumas - o instalador vai instalá-las', '不足分があります - インストーラーが導入します',
        '有缺少的工具 - 安装程序会安装它们', 'ne mancano alcuni: li installerà il setup', 'بعضها غير موجود - سيثبتها برنامج الإعداد'],
    'DinoCrisisME_Setup.exe is not here. Put it next to this file and start again.': [
        'Рядом нет DinoCrisisME_Setup.exe. Положи его рядом с этим файлом и запусти снова.',
        'DinoCrisisME_Setup.exe fehlt hier. Lege sie neben diese Datei und starte erneut.',
        'Falta DinoCrisisME_Setup.exe. Ponlo junto a este archivo y vuelve a iniciarlo.',
        'DinoCrisisME_Setup.exe manque ici. Place-le à côté de ce fichier et relance.',
        'O DinoCrisisME_Setup.exe não está aqui. Coloque-o ao lado deste arquivo e inicie de novo.',
        'DinoCrisisME_Setup.exe がありません。このファイルと同じフォルダーに置いて、もう一度起動してください。',
        '这里没有 DinoCrisisME_Setup.exe。请把它放在本文件旁边，然后重新启动。',
        'Qui manca DinoCrisisME_Setup.exe. Mettilo accanto a questo file e riavvia.',
        'الملف DinoCrisisME_Setup.exe غير موجود هنا. ضعه بجانب هذا الملف ثم ابدأ من جديد.'],
    'Install these programs, then press Install again:': [
        'Поставь эти программы и снова нажми «Установить»:',
        'Installiere diese Programme und drücke dann erneut auf Installieren:',
        'Instala estos programas y pulsa Instalar otra vez:',
        'Installe ces programmes, puis appuie de nouveau sur Installer :',
        'Instale estes programas e clique em Instalar de novo:',
        '次のプログラムをインストールしてから、もう一度インストールを押してください：',
        '请先安装以下程序，然后再次点击安装：',
        'Installa questi programmi, poi premi di nuovo Installa:',
        'ثبت هذه البرامج ثم اضغط على تثبيت مرة أخرى:'],
    'The system partition is read-only. Install distrobox and start setup again.': [
        'Системный раздел только для чтения. Поставь distrobox и запусти установку снова.',
        'Die Systempartition ist schreibgeschützt. Installiere distrobox und starte das Setup erneut.',
        'La partición del sistema es de solo lectura. Instala distrobox y vuelve a iniciar el instalador.',
        "La partition système est en lecture seule. Installe distrobox et relance l'installateur.",
        'A partição do sistema é somente leitura. Instale o distrobox e inicie o instalador de novo.',
        'システムパーティションは読み取り専用です。distrobox をインストールして、もう一度起動してください。',
        '系统分区是只读的。请安装 distrobox，然后重新启动安装程序。',
        'La partizione di sistema è di sola lettura. Installa distrobox e riavvia il setup.',
        'قسم النظام للقراءة فقط. ثبت distrobox ثم ابدأ الإعداد من جديد.'],
    'The system partition is read-only: the build tools go into a container (distrobox).': [
        'Системный раздел только для чтения: программы сборки ставятся в контейнер (distrobox).',
        'Die Systempartition ist schreibgeschützt: Die Build-Programme kommen in einen Container (distrobox).',
        'La partición del sistema es de solo lectura: las herramientas van a un contenedor (distrobox).',
        'La partition système est en lecture seule : les outils vont dans un conteneur (distrobox).',
        'A partição do sistema é somente leitura: as ferramentas vão para um contêiner (distrobox).',
        'システムパーティションは読み取り専用です。ビルドツールはコンテナー（distrobox）に入ります。',
        '系统分区是只读的：构建工具将安装到容器（distrobox）中。',
        'La partizione di sistema è di sola lettura: gli strumenti vanno in un contenitore (distrobox).',
        'قسم النظام للقراءة فقط: توضع أدوات البناء في حاوية (distrobox).'],
}
ru = {}
for m in re.finditer(r'\bS\(\s*((?:%s\s*\+?\s*)+),\s*((?:%s\s*\+?\s*)+)\)' % (STR, STR), CS):
    ru.setdefault(un(m.group(1)), un(m.group(2)))
tr = {}
i = CS.index('TR =\n')
for m in re.finditer(r'\{\s*((?:%s\s*\+?\s*)+),\s*new\[\]\s*\{(.*?)\}\s*\}' % STR, CS[i:CS.index('public static void Main()')], re.S):
    v = [un(x) for x in re.findall(r'(?:%s\s*\+?\s*)+' % STR, m.group(2))]
    tr[un(m.group(1))] = v
src = open(SRC, encoding='utf-8').read()
want = set(re.findall(r"S\(\s*('(?:[^'\\]|\\.)*'|\"(?:[^\"\\]|\\.)*\")", src)) | set(re.findall(r"S\('(?:[^'\\]|\\.)*' if [^()]*?(?:\[0\])? else ('(?:[^'\\]|\\.)*')", src))
want = {eval(w) for w in want} | {'Game disc image:', 'Install to:', 'Downloaded .zip:', 'Installer language', 'Browse...', 'Copy', 'Install', 'Close', 'Play', 'Open folder', 'installed',
                                 'Download the recompiler framework from the address below', 'Create a desktop shortcut',
                                 'Fan mod, not made or endorsed by Capcom. Dino Crisis belongs to Capcom: you need your own disc image.'}
T, bad = {}, []
for w in sorted(want):
    if w in NEW:
        T[w] = NEW[w]
    elif w in tr:
        T[w] = [ru.get(w, '')] + tr[w]
    if len(T.get(w, ())) != len(ORDER) or not all(T[w]):
        bad.append((w, len(T.get(w, ())), [o for o, x in zip(ORDER, T.get(w, ())) if not x]))
if bad:
    sys.exit('no translation: ' + '; '.join(map(repr, bad)))
line = 'TEXTS = {}  # @TEXTS@'
assert src.count(line) == 1
out = src.replace(line, 'TEXTS = json.loads(%r)' % json.dumps(T, ensure_ascii=False, separators=(',', ':')))
readme = [os.path.join(HERE, *p) for p in (('..', '..', 'Game', 'README.txt'), ('..', 'installer', 'README.txt'))]      # the package; the repository on GitHub
ver = re.search(r'Modern Edition v([0-9.]+)', open(next(filter(os.path.exists, readme)), encoding='utf-8').readline()).group(1)      # the version of the README of the package
assert out.count("VERSION = '1.09'") == 1
out = out.replace("VERSION = '1.09'", 'VERSION = %r' % ver)
assert '\r' not in out and "'''" not in out.split("'''", 2)[2].split('# 31.12.2026')[0]
compile(out, 'DinoCrisisME_Setup_Linux.sh', 'exec')
for d in sys.argv[1:]:
    p = os.path.join(d, 'DinoCrisisME_Setup_Linux.sh')
    open(p, 'wb').write(out.encode('utf-8'))
    print(p, 'v' + ver + ',', len(out.encode('utf-8')), 'bytes,', len(T), 'texts in', len(ORDER) + 1, 'languages')
