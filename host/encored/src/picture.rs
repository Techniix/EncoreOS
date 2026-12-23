// SPDX-License-Identifier: GPL-2.0-or-later
//! Pictures on the shared clipboard. Linux applications copy PNG; Mac OS 9's
//! clipboard holds PICT. A PNG becomes a PICT here (version 2, one
//! DirectBitsRect with 24-bit pixels, packed by component; Inside
//! Macintosh: Imaging With QuickDraw, appendix A), which Mac OS only has to
//! put on its clipboard. The other way Mac OS draws its PICT, whatever is
//! in it, and hands over the pixels, which become a PNG.

use std::io::{BufReader, Read, Write};
use std::path::Path;

/// Width, height and rows of red, green and blue bytes.
#[derive(Clone, PartialEq, Debug)]
pub struct Picture {
    pub w: usize,
    pub h: usize,
    pub rgb: Vec<u8>,
}

/// More than this many pixels are made smaller for Mac OS: its clipboard
/// lives in a program's memory.
const MAC_PIXELS: usize = 2 << 20;
/// What a hostile or broken file may ask for.
const MAX_PIXELS: usize = 64 << 20;
/// QuickDraw: a pixel map's row is less than 16 KB
const MAC_SIDE: usize = 4000;

impl Picture {
    pub fn from_png(r: impl Read) -> Result<Picture, String> {
        let mut d = png::Decoder::new_with_limits(BufReaderSeek::all(r)?, png::Limits { bytes: 4 * MAX_PIXELS });
        d.set_transformations(png::Transformations::EXPAND | png::Transformations::STRIP_16);
        let mut r = d.read_info().map_err(|e| e.to_string())?;
        let (w, h) = (r.info().width as usize, r.info().height as usize);
        if w == 0 || h == 0 || w.saturating_mul(h) > MAX_PIXELS {
            return Err(format!("{w} x {h} is too large"));
        }
        let mut buf = vec![0; r.output_buffer_size().ok_or("too large")?];
        let info = r.next_frame(&mut buf).map_err(|e| e.to_string())?;
        let n = info.color_type.samples();
        let mut rgb = Vec::with_capacity(w * h * 3);
        for row in buf.chunks(info.line_size).take(h) {
            for p in row.chunks_exact(n).take(w) {
                // clear parts show paper white, as on a Mac clipboard
                let over = |c: u8, a: u8| ((u32::from(c) * u32::from(a) + 255 * (255 - u32::from(a)) + 127) / 255) as u8;
                match n {
                    1 => rgb.extend([p[0]; 3]),
                    2 => rgb.extend([over(p[0], p[1]); 3]),
                    3 => rgb.extend(p),
                    _ => rgb.extend([over(p[0], p[3]), over(p[1], p[3]), over(p[2], p[3])]),
                }
            }
        }
        if rgb.len() != w * h * 3 {
            return Err("the picture is cut short".into());
        }
        Ok(Picture { w, h, rgb })
    }

    pub fn to_png(&self, out: impl Write) -> Result<(), String> {
        let mut e = png::Encoder::new(out, self.w as u32, self.h as u32);
        e.set_color(png::ColorType::Rgb);
        e.set_depth(png::BitDepth::Eight);
        e.set_compression(png::Compression::Fast);
        let mut w = e.write_header().map_err(|e| e.to_string())?;
        w.write_image_data(&self.rgb).map_err(|e| e.to_string())
    }

    /// 1/n of the size, each pixel the mean of n x n.
    fn smaller(&self, n: usize) -> Picture {
        let (w, h) = ((self.w / n).max(1), (self.h / n).max(1));
        let mut rgb = Vec::with_capacity(w * h * 3);
        for y in 0..h {
            for x in 0..w {
                let mut sum = [0u32; 3];
                let mut count = 0;
                for sy in y * n..((y + 1) * n).min(self.h) {
                    for sx in x * n..((x + 1) * n).min(self.w) {
                        let at = (sy * self.w + sx) * 3;
                        for (s, v) in sum.iter_mut().zip(&self.rgb[at..at + 3]) {
                            *s += u32::from(*v);
                        }
                        count += 1;
                    }
                }
                rgb.extend(sum.map(|s| ((s + count / 2) / count) as u8));
            }
        }
        Picture { w, h, rgb }
    }

    /// The size Mac OS gets, `scale` times smaller again when it had no
    /// memory for it.
    pub fn for_mac(&self, scale: usize) -> Picture {
        let mut n = 1;
        while (self.w / n) * (self.h / n) > MAC_PIXELS || self.w / n > MAC_SIDE || self.h / n > MAC_SIDE {
            n += 1;
        }
        match n * scale.clamp(1, 16) { 1 => self.clone(), n => self.smaller(n) }
    }

    pub fn pict(&self) -> Vec<u8> {
        let (w, h) = (self.w as u16, self.h as u16);
        let mut o = Vec::with_capacity(self.rgb.len() / 2 + 512);
        let mut put = |v: &[u16]| v.iter().for_each(|x| o.extend(x.to_be_bytes()));
        let frame = [0, 0, h, w];
        put(&[0]); // the size's low word: unused in version 2, set below
        put(&frame);
        put(&[0x0011, 0x02ff]);
        put(&[0x0c00, 0xfffe, 0, 0x0048, 0, 0x0048, 0]); // 72 dots per inch
        put(&frame);
        put(&[0, 0]);
        put(&[0x0001, 10]);
        put(&frame);
        // rows of fewer than 8 bytes are never packed
        let packed = self.w * 4 >= 8;
        put(&[0x009a, 0, 0x00ff, 0x8000 | (w * 4)]);
        put(&frame);
        put(&[0, if packed { 4 } else { 1 }, 0, 0, 0x0048, 0, 0x0048, 0, 16, 32, 3, 8, 0, 0, 0, 0, 0, 0]);
        put(&frame);
        put(&frame);
        put(&[0]); // srcCopy
        for row in self.rgb.chunks_exact(self.w * 3) {
            if !packed {
                row.chunks_exact(3).for_each(|p| o.extend([0, p[0], p[1], p[2]]));
                continue;
            }
            let planes: Vec<u8> = (0..3).flat_map(|c| row.iter().skip(c).step_by(3).copied()).collect();
            let bits = pack_bits(&planes);
            if self.w * 4 > 250 { o.extend((bits.len() as u16).to_be_bytes()) } else { o.push(bits.len() as u8) }
            o.extend(bits);
        }
        if o.len() % 2 == 1 {
            o.push(0);
        }
        o.extend([0x00, 0xff]);
        let size = o.len() as u16;
        o[..2].copy_from_slice(&size.to_be_bytes());
        o
    }
}

/// The PNG decoder wants to seek; the file is read whole (it was limited).
struct BufReaderSeek;
impl BufReaderSeek {
    fn all(r: impl Read) -> Result<std::io::Cursor<Vec<u8>>, String> {
        let mut v = Vec::new();
        BufReader::new(r).take(FILE_MAX + 1).read_to_end(&mut v).map_err(|e| e.to_string())?;
        if v.len() as u64 > FILE_MAX { Err("the file is too large".into()) } else { Ok(std::io::Cursor::new(v)) }
    }
}

/// WS_PICTURE_MAX in host/windowserver/wsproto.h
pub const FILE_MAX: u64 = 64 << 20;

/// PackBits: runs of a byte, and stretches of others, at most 128 long.
fn pack_bits(v: &[u8]) -> Vec<u8> {
    let mut o = Vec::with_capacity(v.len() / 2 + 8);
    let mut i = 0;
    while i < v.len() {
        let run = v[i..].iter().take(128).take_while(|b| **b == v[i]).count();
        if run >= 3 {
            o.extend([(257 - run) as u8, v[i]]);
            i += run;
            continue;
        }
        let from = i;
        while i < v.len() && i - from < 128 && !(i + 2 < v.len() && v[i] == v[i + 1] && v[i] == v[i + 2]) {
            i += 1;
        }
        o.push((i - from - 1) as u8);
        o.extend(&v[from..i]);
    }
    o
}

/// The picture the window server saved. The folder is the Linux user's:
/// nothing there is trusted to be what it is called.
pub fn read_file(path: &Path) -> Result<Picture, String> {
    use std::os::unix::fs::OpenOptionsExt;
    let f = std::fs::OpenOptions::new().read(true).custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK).open(path)
        .map_err(|e| e.to_string())?;
    if !f.metadata().map_err(|e| e.to_string())?.is_file() {
        return Err("not a file".into());
    }
    Picture::from_png(f)
}

/// Leaves a picture for the window server, whole or not at all.
pub fn write_file(p: &Picture, path: &Path) -> Result<(), String> {
    write_whole(path, |w| p.to_png(w))
}

/// Writes a file for the window server, which may read it as its owner.
pub fn write_whole(path: &Path, fill: impl FnOnce(&mut std::io::BufWriter<std::fs::File>) -> Result<(), String>) -> Result<(), String> {
    use std::os::unix::fs::{MetadataExt, OpenOptionsExt};
    let tmp = path.with_extension("new");
    let _ = std::fs::remove_file(&tmp);
    let f = std::fs::OpenOptions::new().write(true).create_new(true).mode(0o600).custom_flags(libc::O_NOFOLLOW).open(&tmp)
        .map_err(|e| e.to_string())?;
    let mut w = std::io::BufWriter::new(f);
    fill(&mut w)?;
    let f = w.into_inner().map_err(|e| e.to_string())?;
    if let Some(dir) = path.parent().and_then(|d| std::fs::metadata(d).ok()) {
        let _ = std::os::unix::fs::fchown(&f, Some(dir.uid()), Some(dir.gid()));
    }
    std::fs::rename(&tmp, path).map_err(|e| e.to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(w: usize, h: usize) -> Picture {
        let rgb = (0..h).flat_map(|y| (0..w).flat_map(move |x| [if x < w / 2 { 200 } else { (x * 7) as u8 }, y as u8, 0x33])).collect();
        Picture { w, h, rgb }
    }

    /// QuickDraw's side of it, as Imaging With QuickDraw describes it.
    fn unpict(d: &[u8]) -> Picture {
        let at = |i: usize| u16::from_be_bytes([d[i], d[i + 1]]);
        let (h, w) = (at(6) as usize, at(8) as usize);
        assert_eq!((at(10), at(12), at(14)), (0x0011, 0x02ff, 0x0c00));
        assert_eq!((at(40), at(42)), (0x0001, 10));
        assert_eq!((at(52), at(58)), (0x009a, 0x8000 | (w * 4) as u16));
        let mut i = 58 + 46 + 18;
        let mut rgb = vec![0; w * h * 3];
        for y in 0..h {
            if at(70) == 1 {
                for x in 0..w {
                    rgb[(y * w + x) * 3..][..3].copy_from_slice(&d[i + 1..i + 4]);
                    i += 4;
                }
                continue;
            }
            let n = if w * 4 > 250 { i += 2; at(i - 2) as usize } else { i += 1; d[i - 1] as usize };
            let end = i + n;
            let mut row = vec![];
            while i < end {
                let c = d[i] as i8;
                if c >= 0 { row.extend(&d[i + 1..i + 2 + c as usize]); i += 2 + c as usize }
                else { row.extend(std::iter::repeat_n(d[i + 1], (1 - i32::from(c)) as usize)); i += 2 }
            }
            assert_eq!(row.len(), w * 3);
            for x in 0..w { for c in 0..3 { rgb[(y * w + x) * 3 + c] = row[c * w + x]; } }
        }
        i += i % 2;
        assert_eq!((at(i), i + 2), (0x00ff, d.len()));
        Picture { w, h, rgb }
    }

    #[test]
    fn png_and_pict_hold_the_same_picture() {
        for (w, h) in [(1, 3), (2, 2), (62, 5), (63, 4), (300, 40)] {
            let p = sample(w, h);
            let mut png = vec![];
            p.to_png(&mut png).unwrap();
            assert_eq!(Picture::from_png(&png[..]).unwrap(), p);
            assert_eq!(unpict(&p.pict()), p, "{w} x {h}");
        }
    }

    #[test]
    fn other_pngs_are_understood_and_bad_ones_refused() {
        let mut v = vec![];
        let mut e = png::Encoder::new(&mut v, 2, 1);
        e.set_color(png::ColorType::Rgba);
        e.write_header().unwrap().write_image_data(&[255, 0, 0, 255, 0, 0, 0, 0]).unwrap();
        assert_eq!(Picture::from_png(&v[..]).unwrap().rgb, [255, 0, 0, 255, 255, 255]);
        let mut g = vec![];
        let mut e = png::Encoder::new(&mut g, 9, 1);
        e.set_color(png::ColorType::Grayscale);
        e.set_depth(png::BitDepth::One);
        e.write_header().unwrap().write_image_data(&[0b1010_0000, 0x80]).unwrap();
        assert_eq!(Picture::from_png(&g[..]).unwrap().rgb[..9], [255, 255, 255, 0, 0, 0, 255, 255, 255]);
        assert!(Picture::from_png(&v[..30]).is_err());
        assert!(Picture::from_png(&b"not a picture"[..]).is_err());
    }

    #[test]
    fn large_pictures_are_made_to_fit() {
        let p = sample(5000, 1000).for_mac(1);
        assert_eq!((p.w, p.h), (2500, 500));
        assert_eq!(sample(100, 60).for_mac(2).w, 50);
        let flat = Picture { w: 4, h: 2, rgb: [10, 20, 30].repeat(8) };
        assert_eq!(flat.for_mac(2), Picture { w: 2, h: 1, rgb: [10, 20, 30].repeat(2) });
    }
}
