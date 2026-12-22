"""usr/libexec/encoreos/linux-owner: an update that numbers the Linux user
differently must not take the person's files away from it."""
import os
import pathlib
import subprocess

import pytest

SCRIPT = pathlib.Path(__file__).parents[2] / \
    "os/buildroot/board/encoreos/rootfs-overlay/usr/libexec/encoreos/linux-owner"


@pytest.mark.skipif(os.geteuid() != 0, reason="changes owners")
def test_files_follow_the_user(tmp_path):
    home, app, etc = tmp_path / "linux-home", tmp_path / "native-data", tmp_path / "linux-system/etc"
    for d in (home / "Documents", app / "x", etc):
        d.mkdir(parents=True)
    note, save, mail = home / "Documents/note", app / "x/save", tmp_path / "linux-system/mail"
    outside = tmp_path / "outside"
    for f, u in ((note, 108), (save, 109), (mail, 108), (outside, 108)):
        f.write_text("x")
        os.chown(f, u, u + 7)
    (home / "link").symlink_to(outside)
    (etc / "passwd").write_text("root:x:0:0:root:/root:/bin/bash\nmessagebus:x:109:110::/:/bin/false\n"
                                "linux:x:108:115::/home/linux:/bin/bash\n")
    (etc / "group").write_text("root:x:0:\nlinux:x:115:\n")
    env = dict(os.environ, ENCOREOS_DATA=str(tmp_path), ENCOREOS_LINUX_USER="nobody", ENCOREOS_APP_USER="daemon")
    ids = [int(subprocess.check_output(["id", o, u])) for u in ("nobody", "daemon") for o in ("-u", "-g")]
    nogroup = subprocess.check_output(["id", "-gn", "nobody"], text=True).strip()
    if nogroup != "nobody":             # the script names user and group alike
        script = SCRIPT.read_text().replace('"$luser:$luser"', f'"$luser:{nogroup}"')
    else:
        script = SCRIPT.read_text()
    subprocess.run(["sh", "-c", script], env=env, check=True)
    owner = lambda p: (os.lstat(p).st_uid, os.lstat(p).st_gid)      # noqa: E731
    assert owner(note) == owner(home / "link") == owner(mail) == tuple(ids[:2])
    assert owner(save) == tuple(ids[2:])
    assert owner(outside) == (108, 115)
    assert f"linux:x:{ids[0]}:{ids[1]}:" in (etc / "passwd").read_text()
    assert "messagebus:x:109:110:" in (etc / "passwd").read_text()
    assert f"linux:x:{ids[1]}:" in (etc / "group").read_text()
    # done once, not at every start
    os.chown(note, 5, 5)
    subprocess.run(["sh", "-c", script], env=env, check=True)
    assert owner(note) == (5, 5)
