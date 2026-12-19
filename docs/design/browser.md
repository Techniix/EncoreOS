# The bundled web browser

Owner request (2026-12-18): a better bundled browser, ideally one that
feels like Netscape Navigator.

## What exists for Mac OS 9, and why none is enough alone

| Browser | Engine | Licence / source | Modern web |
|---|---|---|---|
| Classilla 9.3.4b1 (2021, final) | Gecko 1.3 fork (Mozilla Suite, Netscape 6/7 lineage) | MPL 1.1 / GPL; source on SourceForge and the Google Code archive (its GitHub repository is marked defunct) | poor alone; usable with webgate doing HTTPS |
| MacSurf | NetSurf port with macTLS and ES5 JavaScript | GPL-2, but the public repository now holds only a homepage (source withdrawn on 2026-10-22); cannot be bundled | best of the native ones, on real G3s |
| iCab 3, IE 5, Netscape 4.x | — | proprietary; not ours to bundle (user can install their own) | no |

Any browser *inside* Mac OS runs its engine through PowerPC translation,
and none keeps up with today's web.

## Plan

### Now: Classilla, through webgate

Bundle Classilla (Mozilla Suite look, the closest redistributable thing to
Netscape in Mac OS 9) in the Applications folder EncoreOS adds after
Apple's installer, set as the Internet control panel's default browser,
with its proxy pointing at webgate (HTTPS through the gateway, Protoweb on
by default). Source offer per MPL/GPL with the binary.

### Next: "EncoreOS Navigator", a Navigator-feel browser on a modern engine

- **Front end inside Mac OS 9, real Toolbox:** a Mac OS 9 application
  whose menus, windows, dialogs and Navigation Services are Apple's own.
  Its window has the classic layout people remember: a large toolbar of
  labelled buttons (Back, Forward, Reload, Home, Search, Guide, Print,
  Security, Stop), a Location bar with a bookmark button, a personal
  toolbar, an animated activity indicator at the top right, and a status
  bar with the security lock and progress. Original artwork in the
  Platinum style; **no Netscape name, wordmark or "N" logo** (trademarks
  of their owner).
- **Engine on the Linux side, native speed:** WPE WebKit (LGPL;
  Buildroot 2026.11 packages `wpewebkit` 2.50.5, `libwpe`,
  `wpebackend-fdo`, `cog`), rendering off-screen on the PC's GPU. Its
  frames fill the content area of the Mac window through the same
  shared-memory surface path the seamless Linux apps use (M9); input,
  scrolling, cursor shapes and text input go back over the Bridge.
- **Integration:** downloads land in the Mac's Downloads folder with Mac
  types and creators set (Bridge); Internet Config helper for http/https,
  so other Mac apps open links in it; Classilla/IE bookmarks import;
  clipboard both ways; printing through the Mac's Print dialog (PDF on the
  Linux side).
- **Security:** same TLS policy as everything else (WebKit's own TLS on
  Linux); webgate is not needed for this browser.

### Later

- MacSurf, if its source becomes available again under GPL-2: a native
  option for users who prefer everything inside Mac OS.

## Checklist

- [ ] Classilla in the post-install Applications folder, default browser,
      proxy set to webgate (M7)
- [ ] Surface path for Linux content in a Mac window (M9 seamless apps;
      shared by every Linux app)
- [ ] WPE WebKit in the Buildroot image; headless renderer service
- [ ] EncoreOS Navigator front end (Retro68, Appearance Manager), toolbar
      art, activity indicator animation
- [ ] Bookmarks, downloads, Internet Config helper, printing
