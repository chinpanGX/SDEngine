# Shapes.otf を作る。CFF の輪郭を持つ、正方形と円だけのフォント。
# 実行: python Tests/Data/Font/make_shapes_font.py（fontTools が要る。ビルドとテストでは使わない）
# 出力: このスクリプトと同じフォルダの Shapes.otf
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.t2CharStringPen import T2CharStringPen

UNITS_PER_EM = 1000
ADVANCE = 1000
ASCENT = 800
DESCENT = 200
FAMILY = "SDEngine Shapes"
STYLE = "Regular"
POSTSCRIPT_NAME = "SDEngineShapes-Regular"
# 円を 3 次ベジエ 4 本で近似するときの、端の点から制御点までの長さ（半径 300 のとき）。
CIRCLE_HANDLE = 166


def draw_notdef(pen):
    pass


def draw_square(pen):
    pen.moveTo((200, 0))
    pen.lineTo((800, 0))
    pen.lineTo((800, 600))
    pen.lineTo((200, 600))
    pen.closePath()


def draw_circle(pen):
    center_x, center_y, radius, handle = 500, 300, 300, CIRCLE_HANDLE
    right, left = center_x + radius, center_x - radius
    top, bottom = center_y + radius, center_y - radius
    pen.moveTo((right, center_y))
    pen.curveTo((right, center_y + handle), (center_x + handle, top), (center_x, top))
    pen.curveTo((center_x - handle, top), (left, center_y + handle), (left, center_y))
    pen.curveTo((left, center_y - handle), (center_x - handle, bottom), (center_x, bottom))
    pen.curveTo((center_x + handle, bottom), (right, center_y - handle), (right, center_y))
    pen.closePath()


def main():
    glyphs = {".notdef": draw_notdef, "square": draw_square, "circle": draw_circle}
    char_strings = {}
    for name, draw in glyphs.items():
        pen = T2CharStringPen(ADVANCE, None)
        draw(pen)
        char_strings[name] = pen.getCharString()

    builder = FontBuilder(UNITS_PER_EM, isTTF=False)
    builder.setupGlyphOrder(list(glyphs))
    builder.setupCharacterMap({0x25A0: "square", 0x25CF: "circle"})
    builder.setupCFF(POSTSCRIPT_NAME, {"FullName": f"{FAMILY} {STYLE}"}, char_strings, {})
    builder.setupHorizontalMetrics({".notdef": (ADVANCE, 0), "square": (ADVANCE, 200), "circle": (ADVANCE, 200)})
    builder.setupHorizontalHeader(ascent=ASCENT, descent=-DESCENT, lineGap=0)
    builder.setupNameTable({"familyName": FAMILY, "styleName": STYLE, "psName": POSTSCRIPT_NAME})
    builder.setupOS2(sTypoAscender=ASCENT, sTypoDescender=-DESCENT, sTypoLineGap=0, usWinAscent=ASCENT,
                     usWinDescent=DESCENT)
    builder.setupPost()

    # 作るたびに同じ中身にする。時刻を入れると、作り直しただけで差分が出る。
    builder.font.recalcTimestamp = False
    builder.font["head"].created = 0
    builder.font["head"].modified = 0
    builder.save(str(Path(__file__).with_name("Shapes.otf")))


if __name__ == "__main__":
    main()
