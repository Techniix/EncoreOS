# Continuous integration: what needs a hand

Most of EncoreOS builds in GitHub Actions with nothing to set up. One part
does not: the Mac-side drivers that need Apple's Universal Interfaces to
compile.

## Guest drivers (ndrvloader, qemu_vga.ndrv, EncoreOS Display)

`ndrvloader` (the Open Firmware image that installs EncoreOS's virtio
drivers into Mac OS), the VGA display driver and EncoreOS Display are
compiled against Apple's Universal Interfaces (from MPW). Apple's files
must never be in this repository (`docs/clean-room.md`), so CI only gets
them through a secret link, uses them to compile, and keeps nothing of
them.

**Without the secret** (today): `buildroot.yml` takes the drivers from the
`guest-drivers` pre-release, which the owner uploads by hand after a local
build (checksums are checked).

**With the secret**, `buildroot.yml` builds them itself on every image
build, and also keeps them as the `encoreos-guest-drivers` artifact of the
run (the same tarball as the release). `classicvirtio.yml`'s `universal`
job builds them as well.

### Setting it up (once)

1. Put the Universal Interfaces disk image somewhere private that gives a
   **direct download link**: the MacBinary DiskCopy image of MPW 3.5 GM
   ("MPW-GM.img.bin"), the same file used for local builds. Examples:
   a private cloud drive share link that downloads the file itself (for
   Dropbox, end the link with `?dl=1`), or a private server. The link must
   return the file, not a web page; CI checks and stops otherwise.
2. On GitHub: the repository → Settings → Secrets and variables →
   Actions → New repository secret. Name: `INTERFACESFILE`. Value: the
   link. Save.
3. Start a build: Actions → buildroot → Run workflow (or push any change).
   In the log, the step "Prebuilt guest drivers" now says it built them;
   the run has an `encoreos-guest-drivers` artifact.
4. Optional: download that artifact and upload its tarball to the
   `guest-drivers` release, replacing the old one, so builds without the
   secret (forks) get the same drivers.

The link is only read inside the job and never printed. Anyone with
write access to the repository's workflows could read a secret, so keep
the repository's collaborators to people you trust with that file.
