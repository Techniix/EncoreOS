"""OCR phrase matching used to drive Apple's installer."""

from encoreos.oracle.screen import Word, find, norm, parse_tsv


def _w(text, x, y, width=20):
    return Word(text, x, y - 4, x + width, y + 4)


def test_norm_ignores_case_punctuation_and_zero_for_o():
    assert norm("Mac 0S") == norm("mac os")
    assert norm("“Macintosh HD.”") == "macintoshhd"


def test_find_phrase_on_one_line():
    words = [_w("Click", 100, 50), _w("Start", 125, 50), _w("to", 150, 50),
             _w("install", 175, 50), _w("Mac", 300, 80)]
    assert find("Click Start to install", words) == (100, 50)


def test_find_rejects_words_on_different_lines():
    words = [_w("Shut", 100, 50), _w("Down", 125, 90)]
    assert find("Shut Down", words) is None


def test_find_missing():
    assert find("Agree", [_w("Disagree", 10, 10)]) is None


def test_parse_tsv_scales_back_to_screen():
    tsv = ("level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n"
           "5\t1\t1\t1\t1\t1\t300\t150\t60\t30\t91.0\tSpecial\n"
           "5\t1\t1\t1\t1\t2\t0\t0\t3\t3\t5.0\tnoise\n")
    (w,) = parse_tsv(tsv)
    assert w.text == "Special"
    assert (w.x0, w.y0, w.x1, w.y1) == (100, 50, 120, 60)
