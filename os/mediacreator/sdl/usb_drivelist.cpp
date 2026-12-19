/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USB sticks on Windows and Mac OS X for the Media Creator.
 *
 * Listing: Raspberry Pi Imager's drive enumeration (vendor/drivelist,
 * Apache-2.0: SetupAPI and storage IOCTLs on Windows, DiskArbitration and
 * IOKit on macOS). Only disks that are on USB or an SD/MMC reader or
 * removable, not system, not virtual and not read-only are offered.
 *
 * Writing:
 *  - Windows: each of the stick's volumes is opened, locked and dismounted
 *    (FSCTL_LOCK_VOLUME, FSCTL_DISMOUNT_VOLUME; held until the end, so
 *    Windows can't remount them), then \\.\PhysicalDriveN is opened
 *    unbuffered and write-through. The program asks for administrator
 *    rights in its manifest.
 *  - Mac OS X: `diskutil unmountDisk`, then the raw device /dev/rdiskN is
 *    opened through /usr/libexec/authopen, which asks for an administrator
 *    password and passes the open descriptor back over a socket (the
 *    approach and the descriptor-passing code follow Raspberry Pi Imager's
 *    mac/macfile.cpp, Apache-2.0). Raspberry Pi Imager notes that macOS 26
 *    restricts writes through such borrowed descriptors and uses a
 *    privileged helper there; that is a follow-up here.
 * Not yet tried on real sticks (see README).
 */
#include "usb.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "../vendor/drivelist/drivelist.h"

static bool offerable(const Drivelist::DeviceDescriptor &d)
{
    if (!d.error.empty() || d.isSystem || d.isVirtual || d.isReadOnly || d.size == 0) return false;
    return d.isUSB || d.isCard || d.isRemovable;
}

extern "C" int mc_usb_list(mc_dest *out, int max)
{
    int n = 0;
    std::vector<Drivelist::DeviceDescriptor> list;
    try {
        list = Drivelist::ListStorageDevices();
    } catch (...) {
        return 0;
    }
    for (const auto &d : list) {
        if (n >= max) break;
        if (!offerable(d)) continue;
        mc_dest *o = &out[n++];
        double gb = d.size / 1e9;
        std::string name = Drivelist::sanitizeForDisplay(d.description);
        if (name.empty()) name = "USB disk";
        snprintf(o->name, sizeof o->name, "%.40s (%.*f GB)", name.c_str(), gb < 10 ? 1 : 0, gb);
#ifdef __APPLE__
        snprintf(o->path, sizeof o->path, "%s", (d.raw.empty() ? d.device : d.raw).c_str());
#else
        snprintf(o->path, sizeof o->path, "%s", d.device.c_str());
#endif
        o->is_device = 1;
        o->size = d.size;
        o->holds_source = 0;
    }
    return n;
}

#ifdef _WIN32
/* ---------------- Windows ---------------- */
#include <windows.h>
#include <winioctl.h>

struct win_dev {
    HANDLE disk;
    std::vector<HANDLE> volumes;   // locked and dismounted until close
};

static int w_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    win_dev *w = (win_dev *)h;
    OVERLAPPED ov = {};
    ov.Offset = (DWORD)off;
    ov.OffsetHigh = (DWORD)(off >> 32);
    DWORD got = 0;
    return ReadFile(w->disk, buf, len, &got, &ov) && got == len ? 0 : -1;
}

static int w_write(void *h, uint64_t off, const void *buf, uint32_t len)
{
    win_dev *w = (win_dev *)h;
    OVERLAPPED ov = {};
    ov.Offset = (DWORD)off;
    ov.OffsetHigh = (DWORD)(off >> 32);
    DWORD put = 0;
    return WriteFile(w->disk, buf, len, &put, &ov) && put == len ? 0 : -1;
}

static int w_flush(void *h)
{
    return FlushFileBuffers(((win_dev *)h)->disk) ? 0 : -1;
}

static const mc_io win_io = { w_read, w_write, w_flush };

/* the volumes (drive letters) on physical disk number n */
static std::vector<std::string> volumes_on_disk(DWORD n)
{
    std::vector<std::string> out;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(mask & (1u << i))) continue;
        char path[] = "\\\\.\\A:";
        path[4] = (char)('A' + i);
        HANDLE v = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (v == INVALID_HANDLE_VALUE) continue;
        BYTE buf[sizeof(VOLUME_DISK_EXTENTS) + 8 * sizeof(DISK_EXTENT)];
        DWORD ret = 0;
        if (DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, buf, sizeof buf, &ret, NULL)) {
            VOLUME_DISK_EXTENTS *e = (VOLUME_DISK_EXTENTS *)buf;
            for (DWORD k = 0; k < e->NumberOfDiskExtents; k++)
                if (e->Extents[k].DiskNumber == n) { out.push_back(path); break; }
        }
        CloseHandle(v);
    }
    return out;
}

extern "C" int mc_usb_open(const mc_dest *d, const mc_io **io, void **h, char *err, int errlen)
{
    unsigned n = 0;
    if (sscanf(d->path, "\\\\.\\PhysicalDrive%u", &n) != 1) {
        snprintf(err, errlen, "The USB stick's device name was not understood.");
        return -1;
    }
    win_dev *w = new win_dev();
    for (const std::string &vol : volumes_on_disk(n)) {
        HANDLE v = CreateFileA(vol.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, 0, NULL);
        DWORD ret;
        if (v == INVALID_HANDLE_VALUE ||
            !DeviceIoControl(v, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &ret, NULL) ||
            !DeviceIoControl(v, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &ret, NULL)) {
            if (v != INVALID_HANDLE_VALUE) CloseHandle(v);
            mc_usb_close(w);
            snprintf(err, errlen, "A disk on the USB stick is in use. Close any windows or programs using it and try again.");
            return -1;
        }
        w->volumes.push_back(v);
    }
    w->disk = CreateFileA(d->path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
    if (w->disk == INVALID_HANDLE_VALUE) {
        mc_usb_close(w);
        snprintf(err, errlen, "The USB stick could not be opened. Start the Media Creator as an administrator.");
        return -1;
    }
    *io = &win_io;
    *h = w;
    return 0;
}

/* the file's volume (GetVolumePathNameW), and the disks it spans */
extern "C" int mc_usb_holds(const mc_dest *d, const char *path)
{
    unsigned n = 0;
    if (!d->is_device || !path || !*path || sscanf(d->path, "\\\\.\\PhysicalDrive%u", &n) != 1) return 0;
    int wn = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    if (wn <= 0) return 0;
    std::vector<wchar_t> wp((size_t)wn);
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wp.data(), wn);
    wchar_t vol[MAX_PATH];
    if (!GetVolumePathNameW(wp.data(), vol, MAX_PATH)) return 0;
    /* "E:\\" -> "\\\\.\\E:" */
    size_t len = wcslen(vol);
    if (len && vol[len - 1] == L'\\') vol[len - 1] = 0;
    std::wstring dev = std::wstring(L"\\\\.\\") + vol;
    HANDLE v = CreateFileW(dev.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (v == INVALID_HANDLE_VALUE) return 0;
    BYTE buf[sizeof(VOLUME_DISK_EXTENTS) + 8 * sizeof(DISK_EXTENT)];
    DWORD ret = 0;
    int on = 0;
    if (DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, buf, sizeof buf, &ret, NULL)) {
        VOLUME_DISK_EXTENTS *e = (VOLUME_DISK_EXTENTS *)buf;
        for (DWORD k = 0; k < e->NumberOfDiskExtents; k++)
            if (e->Extents[k].DiskNumber == n) on = 1;
    }
    CloseHandle(v);
    return on;
}

extern "C" void mc_usb_close(void *h)
{
    win_dev *w = (win_dev *)h;
    if (!w) return;
    if (w->disk && w->disk != INVALID_HANDLE_VALUE) CloseHandle(w->disk);
    for (HANDLE v : w->volumes) {
        DWORD ret;
        DeviceIoControl(v, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &ret, NULL);
        CloseHandle(v);
    }
    delete w;
}

#elif defined(__APPLE__)
/* ---------------- Mac OS X ---------------- */
#include <Security/Authorization.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

struct mac_dev { int fd; };

static int m_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    return pread(((mac_dev *)h)->fd, buf, len, (off_t)off) == (ssize_t)len ? 0 : -1;
}

static int m_write(void *h, uint64_t off, const void *buf, uint32_t len)
{
    return pwrite(((mac_dev *)h)->fd, buf, len, (off_t)off) == (ssize_t)len ? 0 : -1;
}

static int m_flush(void *h)
{
    return fsync(((mac_dev *)h)->fd) ? -1 : 0;
}

static const mc_io mac_io = { m_read, m_write, m_flush };

/* run authopen and receive the descriptor it passes back over its stdout
 * socket (after Raspberry Pi Imager's openViaHelper, Apache-2.0) */
extern "C" int mc_mac_authopen(const char *path, int flags, const char *prompt)
{
    AuthorizationItem item = { NULL, 0, NULL, 0 };
    std::string right = std::string((flags & O_ACCMODE) == O_RDONLY ? "sys.openfile.readonly."
                                                                     : "sys.openfile.readwrite.") + path;
    item.name = right.c_str();
    AuthorizationRights rights = { 1, &item };
    AuthorizationItem envItem = { "prompt", strlen(prompt), (void *)prompt, 0 };
    AuthorizationEnvironment env = { 1, &envItem };
    AuthorizationRef ref;
    if (AuthorizationCreate(&rights, &env, kAuthorizationFlagInteractionAllowed |
                            kAuthorizationFlagExtendRights | kAuthorizationFlagPreAuthorize, &ref))
        return -1;
    AuthorizationExternalForm ext;
    if (AuthorizationMakeExternalForm(ref, &ext)) { AuthorizationFree(ref, 0); return -1; }

    int sock[2], in[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sock)) { AuthorizationFree(ref, 0); return -1; }
    if (pipe(in)) { close(sock[0]); close(sock[1]); AuthorizationFree(ref, 0); return -1; }
    char mode[8];
    snprintf(mode, sizeof mode, "%d", flags);
    pid_t pid = fork();
    if (pid == 0) {
        close(sock[0]); close(in[1]);
        dup2(sock[1], STDOUT_FILENO);
        dup2(in[0], STDIN_FILENO);
        const char *argv[] = { "/usr/libexec/authopen", "-stdoutpipe", "-extauth", "-o", mode, path, NULL };
        execv(argv[0], (char *const *)argv);
        _exit(127);
    }
    close(sock[1]); close(in[0]);
    if (pid > 0) (void)write(in[1], ext.bytes, sizeof ext.bytes);
    close(in[1]);
    int fd = -1;
    if (pid > 0) {
        char data[CMSG_SPACE(sizeof(int))], ctl[CMSG_SPACE(sizeof(int))];
        struct iovec iov = { data, sizeof data };
        struct msghdr msg = {};
        msg.msg_iov = &iov; msg.msg_iovlen = 1;
        msg.msg_control = ctl; msg.msg_controllen = sizeof ctl;
        ssize_t got;
        do got = recvmsg(sock[0], &msg, 0); while (got == -1 && errno == EINTR);
        struct cmsghdr *c = got > 0 ? CMSG_FIRSTHDR(&msg) : NULL;
        if (c && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof fd);
        int status = 0;
        while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {}
        if (!WIFEXITED(status) || WEXITSTATUS(status)) { if (fd >= 0) close(fd); fd = -1; }
    }
    close(sock[0]);
    AuthorizationFree(ref, 0);
    return fd;
}

extern "C" int mc_usb_open(const mc_dest *d, const mc_io **io, void **h, char *err, int errlen)
{
    /* /dev/rdiskN: unmount every volume of /dev/diskN first */
    std::string raw = d->path, disk = raw;
    size_t r = disk.find("/rdisk");
    if (r != std::string::npos) disk.erase(r + 1, 1);
    std::string cmd = "/usr/sbin/diskutil unmountDisk '" + disk + "' >/dev/null 2>&1";
    if (system(cmd.c_str()) != 0) {
        snprintf(err, errlen, "A disk on the USB stick is in use. Close any windows or programs using it and try again.");
        return -1;
    }
    int fd = mc_mac_authopen(raw.c_str(), O_RDWR, "EncoreOS Media Creator needs to write to the USB stick.");
    if (fd < 0) {
        snprintf(err, errlen, "The USB stick could not be opened. Enter an administrator name and password when asked.");
        return -1;
    }
    fcntl(fd, F_NOCACHE, 1);   /* so verification reads the stick, not the cache */
    mac_dev *m = new mac_dev{ fd };
    *io = &mac_io;
    *h = m;
    return 0;
}

/* the file's file system comes from /dev/diskNsM: on the stick /dev/rdiskN? */
#include <sys/mount.h>
extern "C" int mc_usb_holds(const mc_dest *d, const char *path)
{
    struct statfs fs;
    if (!d->is_device || !path || !*path || statfs(path, &fs)) return 0;
    std::string disk = d->path;
    size_t r = disk.find("/rdisk");
    if (r != std::string::npos) disk.erase(r + 1, 1);       /* /dev/diskN */
    const char *from = fs.f_mntfromname;
    size_t n = disk.size();
    return !strncmp(from, disk.c_str(), n) && (from[n] == 0 || from[n] == 's');
}

extern "C" void mc_usb_close(void *h)
{
    mac_dev *m = (mac_dev *)h;
    if (!m) return;
    close(m->fd);
    delete m;
}
#endif
