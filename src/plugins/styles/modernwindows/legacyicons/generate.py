#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

"""Builds the "Throne Legacy Icons" font and its C array header.

The windows11 and windowsvista styles draw their glyphs from "Segoe Fluent Icons"
and "Segoe MDL2 Assets", which Windows 7 and 8 do not have. This font maps
glyphs of Microsoft's Fluent UI System Icons (MIT) to the same code points, at
the size and position listed in icons.txt.

usage: generate.py <fonts directory of a fluentui-system-icons checkout>

Needs fontTools. Writes ThroneLegacyIcons.ttf and qwindowslegacyiconfont_p.h
next to this script. The current files were made from release 1.1.348
(commit b9d852d0c2b4d4a8e3c23873b83afae8964d74e1) with fontTools 4.60.1.
"""

import argparse
import json
import logging
import os
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont, newTable

FAMILY = 'Throne Legacy Icons'
PS_NAME = 'ThroneLegacyIcons'
VERSION = '1.000'
UPM = 2048
# 2026-01-01, fixed so that the output only changes with its input
TIMESTAMP = 3850070400
HERE = os.path.dirname(os.path.abspath(__file__))


def read_icons(path):
    icons = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.split('#', 1)[0].split()
            if not line:
                continue
            cp, segoe, fluent = int(line[0], 16), line[1], line[2]
            box = tuple(int(v) for v in line[3:7])
            icons.append((cp, segoe, fluent, box))
    return icons


def load_fluent(src):
    fonts = {}
    for style in ('Regular', 'Filled'):
        font = TTFont(os.path.join(src, f'FluentSystemIcons-{style}.ttf'))
        with open(os.path.join(src, f'FluentSystemIcons-{style}.json'), encoding='utf-8') as f:
            names = json.load(f)
        fonts[style.lower()] = (font, names)
    return fonts


def place(fonts, fluent, box):
    font, names = fonts[fluent.rsplit('_', 1)[1]]
    glyph_set = font.getGlyphSet()
    outline = DecomposingRecordingPen(glyph_set)
    glyph_set[font.getBestCmap()[names['ic_fluent_' + fluent]]].draw(outline)

    bounds = BoundsPen(None)
    outline.replay(bounds)
    x0, y0, x1, y1 = bounds.bounds
    bx0, by0, bx1, by1 = box
    scale = min((bx1 - bx0) / (x1 - x0), (by1 - by0) / (y1 - y0))
    dx = (bx0 + bx1) / 2 - scale * (x0 + x1) / 2
    dy = (by0 + by1) / 2 - scale * (y0 + y1) / 2

    pen = TTGlyphPen(None)
    outline.replay(TransformPen(pen, (scale, 0, 0, scale, dx, dy)))
    return pen.glyph()


def build(icons, fonts):
    order = ['.notdef', 'space']
    cmap = {0x20: 'space'}
    glyphs = {'.notdef': TTGlyphPen(None).glyph(), 'space': TTGlyphPen(None).glyph()}
    for cp, _, fluent, box in icons:
        name = 'uni%04X' % cp
        order.append(name)
        cmap[cp] = name
        glyphs[name] = place(fonts, fluent, box)

    fb = FontBuilder(UPM, isTTF=True)
    fb.updateHead(created=TIMESTAMP, modified=TIMESTAMP, flags=0x0003, lowestRecPPEM=6)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    glyf = fb.font['glyf']
    metrics = {}
    for name in order:
        glyf[name].recalcBounds(glyf)
        lsb = glyf[name].xMin if glyf[name].numberOfContours else 0
        metrics[name] = (600 if name == 'space' else UPM, lsb)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=UPM, descent=0, lineGap=0)
    fb.setupNameTable({
        'copyright': 'Copyright (c) 2020 Microsoft Corporation',
        'familyName': FAMILY,
        'styleName': 'Regular',
        'uniqueFontIdentifier': f'{PS_NAME};{VERSION}',
        'fullName': FAMILY,
        'version': f'Version {VERSION}',
        'psName': PS_NAME,
        'description': 'Fluent UI System Icons at the code points of the Segoe icon fonts',
        'licenseDescription': 'MIT License',
        'licenseInfoURL': 'https://github.com/microsoft/fluentui-system-icons/blob/main/LICENSE',
    }, mac=False)
    fb.setupOS2(version=4, usWeightClass=400, usWidthClass=5, fsType=0, fsSelection=0x40,
                sTypoAscender=UPM, sTypoDescender=0, sTypoLineGap=0,
                usWinAscent=UPM, usWinDescent=0, sxHeight=0, sCapHeight=0,
                usDefaultChar=0, usBreakChar=0x20, usMaxContext=0,
                ulUnicodeRange1=0, ulUnicodeRange2=1 << 28, ulUnicodeRange3=0, ulUnicodeRange4=0,
                ulCodePageRange1=1, ulCodePageRange2=0,
                usFirstCharIndex=0x20, usLastCharIndex=max(cmap), achVendID='NONE')
    fb.setupPost(keepGlyphNames=False)
    fb.setupMaxp()
    gasp = newTable('gasp')
    gasp.version = 1
    gasp.gaspRange = {0xFFFF: 0x000A}  # grayscale and symmetric smoothing, no hinting
    fb.font['gasp'] = gasp
    return fb.font


def write_header(data, path):
    lines = []
    for i in range(0, len(data), 12):
        lines.append('    ' + ' '.join('0x%02x,' % b for b in data[i:i + 12]))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(f'''// SPDX-FileCopyrightText: Copyright (c) 2020 Microsoft Corporation
// SPDX-License-Identifier: MIT

// Generated by legacyicons/generate.py from Fluent UI System Icons, do not edit.

#ifndef QWINDOWSLEGACYICONFONT_P_H
#define QWINDOWSLEGACYICONFONT_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

#include <QtCore/qglobal.h>

QT_BEGIN_NAMESPACE

// {FAMILY}, {len(data)} bytes
static const unsigned char qt_windowsLegacyIconFontData[] = {{
''')
        f.write('\n'.join(lines))
        f.write('''
};

QT_END_NAMESPACE

#endif // QWINDOWSLEGACYICONFONT_P_H
''')


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('fluent', help='directory with FluentSystemIcons-{Regular,Filled}.{ttf,json}')
    parser.add_argument('--out', default=HERE, help='output directory')
    args = parser.parse_args()
    logging.getLogger('fontTools').setLevel(logging.ERROR)

    font = build(read_icons(os.path.join(HERE, 'icons.txt')), load_fluent(args.fluent))
    ttf = os.path.join(args.out, 'ThroneLegacyIcons.ttf')
    font.save(ttf)
    with open(ttf, 'rb') as f:
        data = f.read()
    write_header(data, os.path.join(args.out, 'qwindowslegacyiconfont_p.h'))
    print(f'{ttf}: {len(data)} bytes')


if __name__ == '__main__':
    sys.exit(main())
