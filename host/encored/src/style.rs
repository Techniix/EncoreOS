// SPDX-License-Identifier: GPL-2.0-or-later
//! Styled text on the clipboard: Mac OS's style runs ('styl', Inside
//! Macintosh: Text, TextEdit) and the HTML, or from those that have none the
//! RTF, that Linux applications copy.
//!
//! The text itself always crosses as plain text, exactly as it was copied.
//! Styling is found for that text or it is left out: it can never change,
//! move or lose a character. So the HTML is not laid out here; its
//! characters are lined up with those of the plain text the application
//! offered beside it, and lend them their style.
//!
//! A run on the Bridge is 16 bytes, big-endian: where it starts (u32, a
//! byte offset into the UTF-8 text), font (u16, a line of the font list),
//! size in points (u16), face (u8, QuickDraw's: 1 bold, 2 italic, 4
//! underline), 0, and red, green and blue (u16 each). A line of the font
//! list holds names to try one after the other, separated by tabs.

/// The most style runs a text may have (TextEdit's own limit is 1601).
pub const RUNS_MAX: usize = 1600;
/// The most HTML looked at (WS_HTML_MAX in host/windowserver/wsproto.h).
pub const HTML_MAX: u64 = 1 << 20;
const RUN: usize = 16;

#[derive(Debug, Clone, PartialEq, Default)]
pub struct Styled {
    pub runs: Vec<u8>,
    pub fonts: String,
}

#[derive(Debug, Clone, PartialEq)]
struct Style {
    /// Names to try, as in a line of the font list; empty: not said.
    font: String,
    size: f32,
    face: u8,
    rgb: [u8; 3],
}

const BOLD: u8 = 1;
const ITALIC: u8 = 2;
const UNDERLINE: u8 = 4;
/// What text is that says nothing about itself: a browser's 16 pixels are
/// 12 points.
const BASE: f32 = 12.0;

impl Style {
    fn plain() -> Style {
        Style { font: String::new(), size: BASE, face: 0, rgb: [0; 3] }
    }
}

// --- HTML to runs ------------------------------------------------------------

fn entity(name: &str) -> Option<char> {
    if let Some(n) = name.strip_prefix('#') {
        let v = match n.strip_prefix(['x', 'X']) {
            Some(h) => u32::from_str_radix(h, 16).ok()?,
            None => n.parse().ok()?,
        };
        return char::from_u32(v);
    }
    // the ones browsers and office programs write; others only make a
    // character that is not found in the text, which is passed over
    Some(match name {
        "amp" => '&', "lt" => '<', "gt" => '>', "quot" => '"', "apos" => '\'', "nbsp" => '\u{a0}',
        "ndash" => '–', "mdash" => '—', "lsquo" => '‘', "rsquo" => '’', "ldquo" => '“', "rdquo" => '”',
        "hellip" => '…', "bull" => '•', "copy" => '©', "reg" => '®', "trade" => '™', "euro" => '€',
        "auml" => 'ä', "ouml" => 'ö', "uuml" => 'ü', "Auml" => 'Ä', "Ouml" => 'Ö', "Uuml" => 'Ü', "szlig" => 'ß',
        "eacute" => 'é', "egrave" => 'è', "ecirc" => 'ê', "agrave" => 'à', "ccedil" => 'ç', "ntilde" => 'ñ',
        _ => return None,
    })
}

fn unescape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    let mut rest = s;
    while let Some(at) = rest.find('&') {
        out.push_str(&rest[..at]);
        rest = &rest[at..];
        let end = rest.bytes().take(12).position(|b| b == b';');
        match end.and_then(|e| entity(&rest[1..e]).map(|c| (c, e))) {
            Some((c, e)) => {
                out.push(c);
                rest = &rest[e + 1..];
            }
            None => {
                out.push('&');
                rest = &rest[1..];
            }
        }
    }
    out.push_str(rest);
    out
}

fn colour(v: &str) -> Option<[u8; 3]> {
    let v = v.trim().to_ascii_lowercase();
    if let Some(h) = v.strip_prefix('#') {
        if !h.is_ascii() {
            return None;
        }
        let x = |i: usize, n: usize| u8::from_str_radix(&h[i..i + n], 16).ok();
        return match h.len() {
            3 | 4 => Some([x(0, 1)? * 17, x(1, 1)? * 17, x(2, 1)? * 17]),
            6 | 8 => Some([x(0, 2)?, x(2, 2)?, x(4, 2)?]),
            _ => None,
        };
    }
    if let Some(a) = v.strip_prefix("rgb(").or_else(|| v.strip_prefix("rgba(")) {
        let n: Vec<u8> = a.trim_end_matches(')').split([',', ' ', '/']).filter(|p| !p.is_empty()).take(3)
            .filter_map(|p| p.parse::<f32>().ok()).map(|f| f.clamp(0.0, 255.0) as u8).collect();
        return n.try_into().ok();
    }
    Some(match v.as_str() {
        "black" => [0, 0, 0], "white" => [255, 255, 255], "red" => [255, 0, 0], "green" => [0, 128, 0],
        "blue" => [0, 0, 255], "yellow" => [255, 255, 0], "gray" | "grey" => [128, 128, 128],
        "navy" => [0, 0, 128], "maroon" => [128, 0, 0], "purple" => [128, 0, 128], "teal" => [0, 128, 128],
        "olive" => [128, 128, 0], "silver" => [192, 192, 192], "orange" => [255, 165, 0],
        _ => return None,
    })
}

/// A CSS font list as names to try in Mac OS: the names themselves, then
/// the Mac font of the same kind.
fn fonts(list: &str) -> String {
    let mut names: Vec<String> = Vec::new();
    let mut kind = "";
    for f in list.split(',') {
        let f = f.trim().trim_matches(['"', '\'']).trim();
        let l = f.to_ascii_lowercase();
        let k = if l.contains("mono") || l.contains("courier") || l.contains("consol") || l == "monaco" {
            if l.contains("courier") || l.contains("liberation") { "Courier" } else { "Monaco" }
        } else if l.contains("sans") || l.contains("system-ui") || l.contains("helvet") || l.contains("arial") {
            if l.contains("helvet") || l.contains("arial") || l.contains("liberation") { "Helvetica" } else { "Geneva" }
        } else if l.contains("serif") || l.contains("times") || l.contains("roman") || l.contains("georgia") {
            "Times"
        } else {
            ""
        };
        if kind.is_empty() {
            kind = k;
        }
        let generic = matches!(l.as_str(), "serif" | "sans-serif" | "monospace" | "system-ui" | "cursive" | "fantasy" | "inherit" | "initial")
            || l.starts_with('-') || l.starts_with("ui-");
        if !generic && !f.is_empty() && f.len() < 64 && names.len() < 4 && !f.contains(char::is_control) {
            names.push(f.to_string());
        }
    }
    if !kind.is_empty() && !names.iter().any(|n| n == kind) {
        names.push(kind.into());
    }
    names.join("\t")
}

fn font_size(v: &str, parent: f32) -> Option<f32> {
    let v = v.trim().to_ascii_lowercase();
    let num = |unit: &str| v.strip_suffix(unit).and_then(|n| n.trim().parse::<f32>().ok());
    let s = if let Some(n) = num("pt") { n }
        else if let Some(n) = num("px") { n * 0.75 }
        else if let Some(n) = num("rem") { n * BASE }
        else if let Some(n) = num("em") { n * parent }
        else if let Some(n) = num("%") { n / 100.0 * parent }
        else {
            match v.as_str() {
                "xx-small" => 7.0, "x-small" => 7.5, "small" => 10.0, "medium" => 12.0, "large" => 13.5,
                "x-large" => 18.0, "xx-large" => 24.0, "smaller" => parent / 1.2, "larger" => parent * 1.2,
                _ => return None,
            }
        };
    s.is_finite().then(|| s.clamp(4.0, 400.0))
}

fn css(st: &mut Style, parent: f32, text: &str) {
    let set = |st: &mut Style, bit: u8, on: bool| if on { st.face |= bit } else { st.face &= !bit };
    for d in text.split(';') {
        let Some((k, v)) = d.split_once(':') else { continue };
        let v = v.trim().trim_end_matches("!important").trim();
        let l = v.to_ascii_lowercase();
        match k.trim().to_ascii_lowercase().as_str() {
            "font-weight" => set(st, BOLD, l == "bold" || l == "bolder" || l.parse::<u32>().is_ok_and(|n| n >= 600)),
            "font-style" => set(st, ITALIC, l.starts_with("italic") || l.starts_with("oblique")),
            "text-decoration" | "text-decoration-line" => set(st, UNDERLINE, l.contains("underline")),
            "font-family" => st.font = fonts(v),
            "font-size" => if let Some(s) = font_size(v, parent) { st.size = s },
            "color" => if let Some(c) = colour(v) { st.rgb = c },
            _ => {}
        }
    }
}

/// The attributes of a tag this looks at: name and value.
fn attributes(mut s: &str) -> Vec<(String, String)> {
    let mut out = Vec::new();
    loop {
        s = s.trim_start_matches(|c: char| c.is_whitespace() || c == '/');
        if s.is_empty() || out.len() > 64 {
            return out;
        }
        let end = s.find(|c: char| c.is_whitespace() || c == '=').unwrap_or(s.len());
        // a stray "=" is a name of its own, so that this always moves on
        let end = if end == 0 { s.chars().next().map_or(1, char::len_utf8) } else { end };
        let name = s[..end].to_ascii_lowercase();
        s = s[end..].trim_start();
        let mut value = "";
        if let Some(v) = s.strip_prefix('=') {
            let v = v.trim_start();
            let (a, b) = match v.chars().next() {
                Some(q @ ('"' | '\'')) => v[1..].split_once(q).unwrap_or((&v[1..], "")),
                _ => v.split_at(v.find(char::is_whitespace).unwrap_or(v.len())),
            };
            value = a;
            s = b;
        }
        out.push((name, unescape(value)));
    }
}

fn tag_style(parent: &Style, tag: &str, attrs: &[(String, String)]) -> Style {
    let mut st = parent.clone();
    let get = |n: &str| attrs.iter().find(|a| a.0 == n).map(|a| a.1.as_str());
    match tag {
        "b" | "strong" | "th" => st.face |= BOLD,
        "i" | "em" | "cite" | "var" | "dfn" | "address" => st.face |= ITALIC,
        "u" | "ins" => st.face |= UNDERLINE,
        "h1" | "h2" | "h3" | "h4" | "h5" | "h6" => {
            st.face |= BOLD;
            st.size = [24.0, 18.0, 14.0, 12.0, 10.0, 8.0][(tag.as_bytes()[1] - b'1') as usize];
        }
        "code" | "pre" | "tt" | "kbd" | "samp" => st.font = "Monaco".into(),
        "big" => st.size *= 1.2,
        "small" => st.size /= 1.2,
        "a" if get("href").is_some() => {
            st.face |= UNDERLINE;
            st.rgb = [0, 0, 0xEE];
        }
        "font" => {
            if let Some(f) = get("face") { st.font = fonts(f) }
            if let Some(c) = get("color").and_then(colour) { st.rgb = c }
            if let Some(n) = get("size").and_then(|s| s.parse::<usize>().ok()).filter(|n| (1..=7).contains(n)) {
                st.size = [8.0, 10.0, 12.0, 14.0, 18.0, 24.0, 36.0][n - 1];
            }
        }
        _ => {}
    }
    if let Some(s) = get("style") {
        css(&mut st, parent.size, s);
    }
    st
}

fn blank(c: char) -> bool {
    c.is_whitespace() || matches!(c, '\u{a0}' | '\u{200b}' | '\u{feff}')
}

/// The characters of an HTML text that show, without the space between
/// them, each with the number of its style.
fn characters(html: &str) -> (Vec<(char, u32)>, Vec<Style>) {
    const VOID: [&str; 12] = ["br", "img", "hr", "meta", "link", "input", "wbr", "col", "area", "base", "source", "embed"];
    let mut styles = vec![Style::plain()];
    let mut open: Vec<(String, u32)> = Vec::new();
    let mut out = Vec::new();
    let mut rest = html;
    while !rest.is_empty() {
        let now = open.last().map_or(0, |o| o.1);
        let at = rest.find('<').unwrap_or(rest.len());
        out.extend(unescape(&rest[..at]).chars().filter(|c| !blank(*c)).map(|c| (c, now)));
        rest = &rest[at..];
        if rest.is_empty() {
            break;
        }
        if let Some(c) = rest.strip_prefix("<!--") {
            rest = c.split_once("-->").map_or("", |x| x.1);
            continue;
        }
        if !rest[1..].starts_with(|c: char| c.is_ascii_alphabetic() || c == '/' || c == '!' || c == '?') {
            out.push(('<', now));
            rest = &rest[1..];
            continue;
        }
        // the end of the tag: a ">" outside quotes
        let mut quote = 0u8;
        let end = rest.bytes().position(|b| {
            if quote != 0 { if b == quote { quote = 0 } } else if b == b'"' || b == b'\'' { quote = b } else if b == b'>' { return true }
            false
        }).unwrap_or(rest.len());
        let inner = &rest[1..end];
        rest = rest.get(end + 1..).unwrap_or("");
        let closing = inner.starts_with('/');
        let inner = inner.trim_start_matches('/');
        let n = inner.find(|c: char| c.is_whitespace() || c == '/').unwrap_or(inner.len());
        let tag = inner[..n].to_ascii_lowercase();
        if closing {
            if let Some(i) = open.iter().rposition(|o| o.0 == tag) {
                open.truncate(i);
            }
            continue;
        }
        if matches!(tag.as_str(), "style" | "script" | "title" | "template") {
            let close = |i: usize| rest.as_bytes()[i + 2..].get(..tag.len()).is_some_and(|t| t.eq_ignore_ascii_case(tag.as_bytes()));
            rest = rest.match_indices("</").map(|m| m.0).find(|i| close(*i)).map_or("", |i| &rest[i..]);
            continue;
        }
        if VOID.contains(&tag.as_str()) || tag.starts_with(['!', '?']) || inner.ends_with('/') || open.len() >= 512 {
            continue;
        }
        let st = tag_style(&styles[now as usize], &tag, &attributes(&inner[n..]));
        let id = if st == styles[now as usize] { now } else {
            styles.push(st);
            (styles.len() - 1) as u32
        };
        open.push((tag, id));
    }
    (out, styles)
}

/// What the bytes 0x80 to 0x9F are in Windows' character set; the others
/// above are Latin-1's.
const CP1252: [char; 32] = ['€', '\u{81}', '‚', 'ƒ', '„', '…', '†', '‡', 'ˆ', '‰', 'Š', '‹', 'Œ', '\u{8d}', 'Ž', '\u{8f}',
    '\u{90}', '‘', '’', '“', '”', '•', '–', '—', '˜', '™', 'š', '›', 'œ', '\u{9d}', 'ž', 'Ÿ'];

/// The same of an RTF text (Rich Text Format Specification 1.9), as far as
/// characters and their looks go: fonts, colours, size, bold, italic and
/// underline.
fn rtf_characters(rtf: &str) -> (Vec<(char, u32)>, Vec<Style>) {
    #[derive(Clone, Copy, PartialEq)]
    enum In { Text, Fonts, Colours, Skip }
    #[derive(Clone)]
    struct Group { st: Style, place: In, skip: usize }
    let (mut names, mut colours) = (std::collections::HashMap::<i32, String>::new(), Vec::new());
    let (mut font, mut rgb) = (0, [0u8; 3]);
    let mut styles = vec![Style::plain()];
    let mut g = Group { st: Style::plain(), place: In::Text, skip: 1 };
    let mut stack: Vec<Group> = Vec::new();
    let mut out: Vec<(char, u32)> = Vec::new();
    let mut pass = 0;                       // characters after \u for older programs
    let mut high = None;                    // the first half of a pair
    let b = rtf.as_bytes();
    let mut i = 0;
    while i < b.len() {
        let mut ch = None;
        match b[i] {
            b'{' => {
                if stack.len() < 512 { stack.push(g.clone()) } else { return (out, styles) }
                pass = 0;
                i += 1;
            }
            b'}' => {
                let Some(before) = stack.pop() else { break };
                g = before;
                pass = 0;
                i += 1;
            }
            b'\r' | b'\n' => i += 1,
            b'\\' if b.get(i + 1).is_some_and(u8::is_ascii_alphabetic) => {
                let from = i + 1;
                i = from;
                while b.get(i).is_some_and(u8::is_ascii_alphabetic) { i += 1 }
                let word = &rtf[from..i];
                let num = i;
                if b.get(i) == Some(&b'-') { i += 1 }
                while b.get(i).is_some_and(u8::is_ascii_digit) { i += 1 }
                let n: Option<i32> = rtf[num..i].parse().ok();
                if b.get(i) == Some(&b' ') { i += 1 }
                let on = n != Some(0);
                let face = |st: &mut Style, bit: u8, on: bool| if on { st.face |= bit } else { st.face &= !bit };
                match word {
                    "fonttbl" => g.place = In::Fonts,
                    "colortbl" => g.place = In::Colours,
                    "stylesheet" | "info" | "pict" | "object" | "header" | "headerl" | "headerr" | "headerf" | "footer" | "footerl"
                        | "footerr" | "footerf" | "footnote" | "fldinst" | "listtable" | "listoverridetable" | "generator" => g.place = In::Skip,
                    "f" if g.place == In::Fonts => font = n.unwrap_or(0),
                    "f" => g.st.font = names.get(&n.unwrap_or(0)).cloned().unwrap_or_default(),
                    "red" => rgb[0] = n.unwrap_or(0) as u8,
                    "green" => rgb[1] = n.unwrap_or(0) as u8,
                    "blue" => rgb[2] = n.unwrap_or(0) as u8,
                    "cf" => g.st.rgb = colours.get(n.unwrap_or(0).max(0) as usize).copied().unwrap_or([0; 3]),
                    "fs" => g.st.size = (n.unwrap_or(24) as f32 / 2.0).clamp(4.0, 400.0),
                    "b" => face(&mut g.st, BOLD, on),
                    "i" => face(&mut g.st, ITALIC, on),
                    "ul" | "uld" | "uldb" | "ulw" | "ulth" | "uldash" | "ulwave" => face(&mut g.st, UNDERLINE, on),
                    "ulnone" => face(&mut g.st, UNDERLINE, false),
                    "plain" => g.st = Style::plain(),
                    "uc" => g.skip = n.unwrap_or(1).clamp(0, 16) as usize,
                    "u" => {
                        let v = n.unwrap_or(0) as u16;
                        pass = g.skip;
                        let c = match (high.take(), v) {
                            (_, 0xD800..=0xDBFF) => { high = Some(v); None }
                            (Some(h), 0xDC00..=0xDFFF) => char::from_u32(0x10000 + ((u32::from(h) & 0x3FF) << 10) + (u32::from(v) & 0x3FF)),
                            _ => char::from_u32(v.into()),
                        };
                        if let (Some(c), In::Text) = (c, g.place) {
                            add(&mut out, &mut styles, &g.st, c);
                        }
                    }
                    "emdash" => ch = Some('—'),
                    "endash" => ch = Some('–'),
                    "lquote" => ch = Some('‘'),
                    "rquote" => ch = Some('’'),
                    "ldblquote" => ch = Some('“'),
                    "rdblquote" => ch = Some('”'),
                    "bullet" => ch = Some('•'),
                    _ => {}
                }
            }
            b'\\' => {
                match b.get(i + 1) {
                    Some(b'\'') => {
                        let v = rtf.get(i + 2..i + 4).and_then(|h| u8::from_str_radix(h, 16).ok());
                        ch = v.map(|v| if (0x80..0xA0).contains(&v) { CP1252[usize::from(v) - 0x80] } else { v.into() });
                        i += if v.is_some() { 4 } else { 2 };
                    }
                    Some(b'*') => {
                        g.place = In::Skip;
                        i += 2;
                    }
                    Some(c @ (b'\\' | b'{' | b'}')) => {
                        ch = Some(char::from(*c));
                        i += 2;
                    }
                    Some(c) if c.is_ascii() => i += 2,      // \~ \- \_: no text, or blank
                    _ => i += 1,
                }
            }
            _ => {
                ch = rtf[i..].chars().next();
                i += ch.map_or(1, char::len_utf8);
            }
        }
        let Some(c) = ch else { continue };
        if pass > 0 {
            pass -= 1;
            continue;
        }
        match g.place {
            In::Text => add(&mut out, &mut styles, &g.st, c),
            In::Fonts if c == ';' => {
                let n = names.entry(font).or_default();
                *n = fonts(n);
            }
            In::Fonts if names.len() < 512 => names.entry(font).or_default().push(c),
            In::Colours if c == ';' && colours.len() < 1024 => colours.push(std::mem::take(&mut rgb)),
            _ => {}
        }
    }
    return (out, styles);

    fn add(out: &mut Vec<(char, u32)>, styles: &mut Vec<Style>, st: &Style, c: char) {
        if blank(c) {
            return;
        }
        let last = out.last().map_or(0, |o| o.1);
        let id = if styles[last as usize] == *st { last } else {
            styles.push(st.clone());
            (styles.len() - 1) as u32
        };
        out.push((c, id));
    }
}

/// The styling an HTML or RTF text gives this plain text; None when it gives
/// none, or when the two are not the same text.
pub fn from_html(html: &str, text: &str) -> Option<Styled> {
    let (chars, styles) = if html.starts_with("{\\rtf") { rtf_characters(html) } else { characters(html) };
    let plain: Vec<(usize, char)> = text.char_indices().filter(|c| !blank(c.1)).collect();
    if plain.is_empty() {
        return None;
    }
    let mut at = 0;
    let mut met = 0;
    let mut end = 0;                        // behind the last character found in both
    let mut runs: Vec<(usize, u32)> = Vec::new();
    for (i, &(pos, c)) in plain.iter().enumerate() {
        if chars.get(at).map(|x| x.0) != Some(c) {
            // something only one of them shows (a list's bullet, an image's
            // name): go on where the next few characters agree
            let next: Vec<char> = plain[i..plain.len().min(i + 4)].iter().map(|p| p.1).collect();
            let window = &chars[at.min(chars.len())..chars.len().min(at + 256)];
            match window.windows(next.len()).position(|w| w.iter().map(|x| x.0).eq(next.iter().copied())) {
                Some(k) => at += k,
                None => continue,           // keeps the style of what is before it
            }
        }
        let st = chars[at].1;
        at += 1;
        met += 1;
        if runs.last().is_none_or(|r| styles[r.1 as usize] != styles[st as usize]) {
            // What only the plain text has between the two: a line's indent
            // and bullet go with the line, and an underline ends with its
            // last word
            let between = &text[end..pos];
            let ends = |s: u32| styles[s as usize].face & UNDERLINE != 0;
            let from = match (runs.last(), between.rfind('\n')) {
                (None, _) => 0,
                (_, Some(n)) => end + n + 1,
                (Some(r), None) if ends(r.1) && !ends(st) => end,
                _ => pos,
            };
            runs.push((from, st));
        }
        end = pos + c.len_utf8();
    }
    if met * 10 < plain.len() * 8 || runs.len() > RUNS_MAX || runs.iter().all(|r| styles[r.1 as usize] == Style::plain()) {
        return None;
    }
    let mut out = Styled::default();
    let mut names: Vec<&str> = Vec::new();
    for (pos, st) in runs {
        let st = &styles[st as usize];
        let font = if st.font.is_empty() { "Geneva" } else { &st.font };
        let n = names.iter().position(|x| *x == font).unwrap_or_else(|| {
            names.push(font);
            names.len() - 1
        });
        // text for a dark page would not show on Mac OS's white one
        let [r, g, b] = st.rgb;
        let light = u32::from(r) * 299 + u32::from(g) * 587 + u32::from(b) * 114 > 200_000;
        let rgb = if light { [0; 3] } else { st.rgb };
        out.runs.extend((pos as u32).to_be_bytes());
        out.runs.extend((n as u16).to_be_bytes());
        out.runs.extend((st.size.round() as u16).to_be_bytes());
        out.runs.extend([st.face, 0]);
        for c in rgb {
            out.runs.extend((u16::from(c) * 257).to_be_bytes());
        }
    }
    out.fonts = names.join("\n");
    (out.fonts.len() <= 4000).then_some(out)
}

// --- runs to HTML ------------------------------------------------------------

fn escape(out: &mut String, text: &str, line_start: &mut bool) {
    let mut space = *line_start;            // a space here would be dropped
    let mut it = text.chars().peekable();
    while let Some(c) = it.next() {
        match c {
            '\r' | '\n' => {
                if c == '\r' && it.peek() == Some(&'\n') { it.next(); }
                out.push_str("<br>");
                space = true;
                continue;
            }
            ' ' if space => out.push_str("&nbsp;"),
            ' ' => out.push(' '),
            '\t' => out.push_str("<span style=\"white-space:pre\">\t</span>"),
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            c if c.is_control() => {}
            c => out.push(c),
        }
        space = c == ' ' && !space;
    }
    *line_start = space;
}

/// The HTML for a text copied in Mac OS with these runs; None when they do
/// not fit it. A line of `fonts` is one Mac font's name.
pub fn to_html(text: &str, runs: &[u8], fonts: &str) -> Option<String> {
    if runs.is_empty() || runs.len() % RUN != 0 || runs.len() / RUN > RUNS_MAX {
        return None;
    }
    let names: Vec<&str> = fonts.split('\n').collect();
    let mut out = String::from("<meta http-equiv=\"content-type\" content=\"text/html; charset=utf-8\">");
    let start = |r: &[u8]| u32::from_be_bytes([r[0], r[1], r[2], r[3]]) as usize;
    let all: Vec<&[u8]> = runs.chunks_exact(RUN).collect();
    let mut line_start = true;
    for (i, r) in all.iter().enumerate() {
        let from = if i == 0 { 0 } else { start(r) };
        let to = all.get(i + 1).map_or(text.len(), |n| start(n)).min(text.len());
        let part = text.get(from..to)?;     // out of order or inside a character: not this text's
        if part.is_empty() {
            continue;
        }
        let word = |k: usize| u16::from_be_bytes([r[k], r[k + 1]]);
        let name: String = names.get(word(4) as usize).unwrap_or(&"").chars()
            .filter(|c| c.is_alphanumeric() || " -_.".contains(*c)).take(63).collect();
        out.push_str("<span style=\"");
        if !name.is_empty() {
            let kind = match name.as_str() {
                "Monaco" | "Courier" | "Courier New" | "Andale Mono" => "monospace",
                "Geneva" | "Helvetica" | "Chicago" | "Charcoal" | "Arial" | "Verdana" | "Trebuchet MS" | "Arial Black"
                    | "Capitals" | "Gadget" | "Sand" | "Techno" | "Textile" | "Impact" | "Comic Sans MS" => "sans-serif",
                _ => "serif",
            };
            out.push_str(&format!("font-family:'{name}',{kind};"));
        }
        if word(6) > 0 {
            out.push_str(&format!("font-size:{}pt;", word(6).min(999)));
        }
        out.push_str(&format!("color:#{:02x}{:02x}{:02x}\">", r[10], r[12], r[14]));
        let face: Vec<&str> = [(BOLD, "b"), (ITALIC, "i"), (UNDERLINE, "u")].iter().filter(|f| r[8] & f.0 != 0).map(|f| f.1).collect();
        for f in &face { out.push_str(&format!("<{f}>")); }
        escape(&mut out, part, &mut line_start);
        for f in face.iter().rev() { out.push_str(&format!("</{f}>")); }
        out.push_str("</span>");
    }
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// "start font size face colour" of every run
    fn show(s: &Styled) -> Vec<String> {
        let names: Vec<&str> = s.fonts.split('\n').collect();
        s.runs.chunks_exact(RUN).map(|r| format!("{} {} {} {} {:02x}{:02x}{:02x}",
            u32::from_be_bytes(r[..4].try_into().unwrap()), names[r[5] as usize].replace('\t', "|"), r[7], r[8], r[10], r[12], r[14])).collect()
    }

    #[test]
    fn a_browsers_selection() {
        // Firefox: only the markup; line breaks and bullets are the plain text's
        let html = "<meta http-equiv=\"content-type\" content=\"text/html; charset=utf-8\"><h2>Mac &amp; Linux</h2>\n\
                    <p>One <b>bold <i>both</i></b> and a <a href=\"http://x/?a=1&amp;b=2\">link</a>.</p><ul><li>caf&eacute;</li></ul>";
        let text = "Mac & Linux\n\nOne bold both and a link.\n\n    • café";
        let s = from_html(html, text).unwrap();
        assert_eq!(show(&s), ["0 Geneva 18 1 000000", "13 Geneva 12 0 000000", "17 Geneva 12 1 000000", "22 Geneva 12 3 000000",
                              "27 Geneva 12 0 000000", "33 Geneva 12 4 0000ee", "37 Geneva 12 0 000000"]);
    }

    #[test]
    fn what_only_the_plain_text_has() {
        let html = "<u>word</u> next<ul><li><i>one</i></li><li>two</li></ul>";
        let s = from_html(html, "word next\n\n    • one\n    • two").unwrap();
        assert_eq!(show(&s), ["0 Geneva 12 4 000000", "4 Geneva 12 0 000000", "11 Geneva 12 2 000000", "23 Geneva 12 0 000000"]);
    }

    #[test]
    fn an_office_programs_selection() {
        let html = "<html><head><title>no</title><style type=\"text/css\">p { color: red }</style></head><body>\
                    <p><font face=\"Liberation Serif, serif\"><font size=\"4\" style=\"font-size: 14pt\">Large</font></font>\
                    <span style='font-family:\"Courier New\", monospace; color:#C00; font-size:16px; font-weight:700'>mono</span></p></body></html>";
        let s = from_html(html, "Largemono").unwrap();
        assert_eq!(show(&s), ["0 Liberation Serif|Times 14 0 000000", "5 Courier New|Courier 12 1 cc0000"]);
    }

    #[test]
    fn rtf_of_a_program_without_html() {
        let rtf = r"{\rtf1\ansi\uc1{\fonttbl{\f0\fswiss\fcharset0 Arial;}{\f1\froman Times New Roman;}}{\colortbl;\red255\green0\blue0;\red0\green0\blue255;}
{\*\generator Some Program;}{\info{\title Not this}}\f0\fs24 Caf\'e9 {\b bold \cf1 red\b0  thin}\par
\f1\fs48\i Gr\u252?\u223?e\i0  \'93\{x\}\'94 \u-10179?\u-8704?\ul u\ulnone .}";
        let text = "Café bold red thin\nGrüße “{x}” 😀u.";
        let s = from_html(rtf, text).unwrap();
        let run = |n: usize| { let r = &s.runs[n * RUN..][..RUN]; (text[u32::from_be_bytes(r[..4].try_into().unwrap()) as usize..].chars().next().unwrap(), r[5], r[7], r[8], [r[10], r[12], r[14]]) };
        assert_eq!(s.fonts, "Arial\tHelvetica\nTimes New Roman\tTimes");
        assert_eq!((0..s.runs.len() / RUN).map(run).collect::<Vec<_>>(), [
            ('C', 0, 12, 0, [0; 3]), ('b', 0, 12, BOLD, [0; 3]), ('r', 0, 12, BOLD, [255, 0, 0]), ('t', 0, 12, 0, [255, 0, 0]),
            ('G', 1, 24, ITALIC, [0; 3]), ('“', 1, 24, 0, [0; 3]), ('u', 1, 24, UNDERLINE, [0; 3]), ('.', 1, 24, 0, [0; 3])]);
        // broken ones do no harm
        for end in (0..rtf.len()).filter(|n| rtf.is_char_boundary(*n)) {
            let _ = from_html(&rtf[..end], text);
            let _ = from_html(&format!("{{\\rtf{}", &rtf[end..]), text);
        }
        assert!(from_html(&format!("{{\\rtf{}", "{".repeat(9000)), text).is_none());
    }

    #[test]
    fn plain_text_stays_plain() {
        assert_eq!(from_html("<p>Nothing special</p>", "Nothing special"), None);
        // another text altogether
        assert_eq!(from_html("<b>Something else entirely</b>", "0123456789 xyz"), None);
        assert_eq!(from_html("", "x"), None);
        assert_eq!(from_html("<b>x</b>", " \n"), None);
        // text for a dark page is black here
        let s = from_html("<span style=\"color: rgb(250, 250, 250); font-weight: bold\">night</span>", "night").unwrap();
        assert_eq!(show(&s), ["0 Geneva 12 1 000000"]);
    }

    #[test]
    fn broken_html_does_no_harm() {
        for h in ["<", "<b", "<b x='", "a<b>c</i></b></b>", "<a =\"\" = = href>x", "<!-- ", "<style>x", "a < b & c &#xD800; &#99999999; &;",
                  "<é>x</é>", "<p style=\"font-size:1e99px;color:#ééé;font-size:NaNpx\">x", "</", "<//>", "<b>&éééééééééééé;"] {
            let _ = from_html(h, "a c x");
        }
        let deep = "<b>".repeat(100_000) + "x";
        assert_eq!(show(&from_html(&deep, "x").unwrap()), ["0 Geneva 12 1 000000"]);
        // more runs than Mac OS takes: plain
        let many: String = (0..RUNS_MAX + 2).map(|i| if i % 2 == 0 { "<b>x</b>" } else { "x" }).collect();
        assert_eq!(from_html(&many, &"x".repeat(RUNS_MAX + 2)), None);
    }

    fn run(start: u32, font: u16, size: u16, face: u8, rgb: [u8; 3]) -> Vec<u8> {
        let mut r = start.to_be_bytes().to_vec();
        r.extend(font.to_be_bytes());
        r.extend(size.to_be_bytes());
        r.extend([face, 0]);
        for c in rgb { r.extend((u16::from(c) * 257).to_be_bytes()) }
        r
    }

    #[test]
    fn mac_text_becomes_html() {
        let text = "Caf\u{e9}  <1>\rnext\tx";
        let mut runs = run(0, 0, 12, 0, [0; 3]);
        runs.extend(run(7, 1, 9, 3, [255, 0, 16]));
        let html = to_html(text, &runs, "Geneva\nMonaco").unwrap();
        assert!(html.ends_with("<span style=\"font-family:'Geneva',sans-serif;font-size:12pt;color:#000000\">Café &nbsp;</span>\
            <span style=\"font-family:'Monaco',monospace;font-size:9pt;color:#ff0010\"><b><i>&lt;1&gt;<br>next<span style=\"white-space:pre\">\t</span>x</i></b></span>"), "{html}");
        // and home again
        let back = from_html(&html, text).unwrap();
        assert_eq!(show(&back), ["0 Geneva 12 0 000000", "7 Monaco 9 3 ff0010"]);
        assert_eq!(back.runs, runs);
    }

    #[test]
    fn runs_of_another_text_are_refused() {
        let mut split = run(0, 0, 12, 0, [0; 3]);
        split.extend(run(4, 0, 12, 1, [0; 3]));
        assert_eq!(to_html("Café", &split, "Geneva"), None);         // inside the é
        let mut back = run(0, 0, 12, 0, [0; 3]);
        back.extend(run(3, 0, 12, 1, [0; 3]));
        back.extend(run(1, 0, 12, 0, [0; 3]));
        assert_eq!(to_html("abcdef", &back, "Geneva"), None);
        assert_eq!(to_html("abc", &[1, 2, 3], ""), None);
        // a font's name cannot leave the attribute it is in
        let h = to_html("x", &run(0, 0, 12, 0, [0; 3]), "A'\"><script>").unwrap();
        assert!(h.contains("font-family:'Ascript',serif"), "{h}");
    }
}
