// SPDX-License-Identifier: GPL-2.0-or-later
//! Where the PC's sound goes and comes from: speakers, headphones, a
//! screen, a Bluetooth headset (the Control Strip's EncoreOS Sound Device,
//! os/sound/strip). Mac OS's own volume stays Mac OS's; this chooses the
//! device behind it, for Mac and Linux programs alike, through
//! WirePlumber's `wpctl` (or `$ENCORED_WPCTL`), which remembers it.

use crate::within::Within;
use std::process::{Command, Stdio};

#[derive(Debug, PartialEq)]
pub struct Endpoint {
    pub output: bool,
    pub id: u32,
    pub name: String,
    pub chosen: bool,
}

/// The Sinks and Sources of `wpctl status`'s Audio part:
/// ` │  *   50. Built-in Audio Analog Stereo        [vol: 0.40]`
pub fn parse(text: &str) -> Vec<Endpoint> {
    let mut v = Vec::new();
    let (mut audio, mut output) = (false, None);
    for l in text.lines() {
        if !l.starts_with([' ', '\t', '│', '├', '└']) {
            audio = l.trim() == "Audio";
            output = None;
            continue;
        }
        if !audio {
            continue;
        }
        let t = l.trim_start_matches([' ', '│', '├', '└', '─']).trim_end();
        if t.ends_with(':') && !t.contains('.') {
            output = match t { "Sinks:" => Some(true), "Sources:" => Some(false), _ => None };
            continue;
        }
        let Some(out) = output else { continue };
        let (chosen, t) = match t.strip_prefix('*') { Some(r) => (true, r.trim_start()), None => (false, t) };
        let Some((id, name)) = t.split_once(". ") else { continue };
        let Ok(id) = id.trim().parse() else { continue };
        let name = name.rsplit_once("[vol:").map_or(name, |(n, _)| n).trim();
        v.push(Endpoint { output: out, id, name: tidy(name), chosen });
    }
    v
}

/// PipeWire's names end in the card profile's: "Built-in Audio Analog
/// Stereo" is "Built-in Audio" to a person.
fn tidy(name: &str) -> String {
    let mut n = name;
    for end in [" Analog Stereo", " Digital Stereo", " Stereo", " Mono", " Analog"] {
        if let Some(r) = n.strip_suffix(end) && !r.is_empty() {
            n = r;
            break;
        }
    }
    n.replace('\t', " ")
}

fn wpctl(args: &[&str]) -> Option<String> {
    let prog = std::env::var("ENCORED_WPCTL").unwrap_or_else(|_| "wpctl".into());
    let mut c = Command::new(prog);
    if std::env::var_os("PIPEWIRE_RUNTIME_DIR").is_none() {
        c.env("PIPEWIRE_RUNTIME_DIR", "/run/pipewire");
    }
    let o = c.args(args).env("LC_ALL", "C.UTF-8").stdin(Stdio::null()).output_within(5).ok()?;
    o.status.success().then(|| String::from_utf8_lossy(&o.stdout).into_owned())
}

/// output(1/0) TAB id TAB name TAB chosen(1/0)
pub fn devices() -> Vec<String> {
    let mut v = parse(&wpctl(&["status"]).unwrap_or_default());
    // two of the same name are told apart
    for i in 1..v.len() {
        let same = v[..i].iter().filter(|e| e.output == v[i].output && (e.name == v[i].name || e.name.starts_with(&format!("{} (", v[i].name)))).count();
        if same > 0 { v[i].name = format!("{} ({})", v[i].name, same + 1); }
    }
    v.iter().map(|e| format!("{}\t{}\t{}\t{}", u8::from(e.output), e.id, e.name, u8::from(e.chosen))).collect()
}

pub fn choose(id: u32) -> Result<(), (String, String)> {
    wpctl(&["set-default", &id.to_string()]).map(|_| ())
        .ok_or(("failed".into(), "That sound device is no longer there.".into()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_wpctl_status() {
        let s = "PipeWire 'pipewire-0' [1.4.9, root@encoreos, cookie:1]\n └─ Clients:\n        33. WirePlumber                         [1.4.9]\n\nAudio\n ├─ Devices:\n │      42. Built-in Audio                      [alsa]\n │  \n ├─ Sinks:\n │  *   50. Built-in Audio Analog Stereo        [vol: 0.40]\n │      61. HDA NVidia Digital Stereo (HDMI)    [vol: 1.00 MUTED]\n │  \n ├─ Sources:\n │      51. Built-in Audio Analog Stereo        [vol: 1.00]\n │  *   70. USB Microphone Mono                 [vol: 1.00]\n │  \n ├─ Filters:\n │  \n └─ Streams:\n        80. encoreos                                                    \n             81. output_FL       > ALC255:playback_FL\t[active]\n\nVideo\n ├─ Sources:\n │  *   90. Webcam\n";
        let v = parse(s);
        let g: Vec<_> = v.iter().map(|e| (e.output, e.id, e.name.as_str(), e.chosen)).collect();
        assert_eq!(g, [(true, 50, "Built-in Audio", true), (true, 61, "HDA NVidia Digital Stereo (HDMI)", false),
                       (false, 51, "Built-in Audio", false), (false, 70, "USB Microphone", true)]);
        assert!(parse("").is_empty());
    }
}
