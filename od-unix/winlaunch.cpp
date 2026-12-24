/*
 * Unix "ahi_winuae" trap (boot ROM rtarea + 0xFFC0): the native-library
 * calls (d0 = 100..103) used by C:winlaunch, which AmiKit's RabbitHole uses
 * to start host programs ("winlaunch firefox", "winlaunch https://...").
 *
 * WinUAE answers these with a fake winlaunch.alib whose _launch calls
 * ShellExecute (od-win32/ahidsound_dsonly.cpp). Here _launch starts the
 * host program detached: URLs and existing files go to xdg-open, a bare
 * program name ("firefox", "vlc.exe") runs from PATH. Nothing goes through
 * a shell. Like WinUAE, it is only active with native_code=true.
 * The AHI sound opcodes are not implemented and return 0.
 */

#include "sysconfig.h"
#include "sysdeps.h"

#include "options.h"
#include "memory.h"
#include "newcpu.h"
#include "autoconf.h"
#include "traps.h"
#include "parallel.h"

#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

#define UNIX_FAKE_WINLAUNCH 0xfffffffe
#define UNIX_WINLAUNCH_FUNC 4

/* "firefox.exe" -> "firefox"; only plain names, no paths or shell syntax */
static bool winlaunch_program_name(const std::string &in, std::string *out)
{
    std::string s = in;
    if (s.size() > 4 && !strcasecmp(s.c_str() + s.size() - 4, ".exe")) {
        s.resize(s.size() - 4);
    }
    if (s.empty() || s.size() > 64) {
        return false;
    }
    for (char c : s) {
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '+')) {
            return false;
        }
    }
    for (char &c : s) {
        c = (char)tolower((unsigned char)c);
    }
    *out = s;
    return true;
}

static bool winlaunch_in_path(const std::string &name)
{
    const char *path = getenv("PATH");
    std::string p = path && path[0] ? path : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= p.size()) {
        size_t end = p.find(':', start);
        std::string dir = p.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty()) {
            std::string f = dir + "/" + name;
            if (access(f.c_str(), X_OK) == 0) {
                return true;
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return false;
}

static std::vector<std::string> winlaunch_split(const char *s)
{
    std::vector<std::string> v;
    std::string cur;
    bool quote = false;
    for (; s && *s; s++) {
        if (*s == '"') {
            quote = !quote;
        } else if (*s == ' ' && !quote) {
            if (!cur.empty()) {
                v.push_back(cur);
                cur.clear();
            }
        } else {
            cur += *s;
        }
    }
    if (!cur.empty()) {
        v.push_back(cur);
    }
    return v;
}

/* fork twice so the program is not our child and never becomes a zombie */
static bool winlaunch_spawn(const std::vector<std::string> &argv)
{
    pid_t pid = fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        setsid();
        if (fork() != 0) {
            _exit(0);
        }
        std::vector<char *> a;
        for (const std::string &s : argv) {
            a.push_back(const_cast<char *>(s.c_str()));
        }
        a.push_back(nullptr);
        signal(SIGPIPE, SIG_DFL);
        execvp(a[0], a.data());
        _exit(127);
    }
    int status;
    waitpid(pid, &status, 0);
    return true;
}

/* returns the ShellExecute-style result winlaunch expects: 0 = ok, 2 = not found */
static uae_u32 winlaunch_launch(const char *file, const char *parms)
{
    std::string f = file ? file : "";
    std::vector<std::string> argv;
    struct stat st;
    std::string prog;
    bool is_url = f.find("://") != std::string::npos || !f.compare(0, 7, "mailto:");
    if (!is_url) {
        /* AmiKit passes RabbitHole files as Windows-style paths relative to
           the WinUAE directory (..\AmiKit\RabbitHole\T\x); the launcher
           runs us from that directory. */
        for (char &c : f) {
            if (c == '\\') {
                c = '/';
            }
        }
    }
    char resolved[PATH_MAX];
    if (is_url) {
        argv = { "xdg-open", f };
    } else if (f.find('/') != std::string::npos && stat(f.c_str(), &st) == 0 &&
        realpath(f.c_str(), resolved)) {
        argv = { "xdg-open", resolved };
    } else if (winlaunch_program_name(f, &prog) && winlaunch_in_path(prog)) {
        argv.push_back(prog);
        for (const std::string &p : winlaunch_split(parms)) {
            argv.push_back(p);
        }
    } else {
        write_log(_T("winlaunch: '%s' not found on host\n"), f.c_str());
        return 2;
    }
    write_log(_T("winlaunch: %s%s%s\n"), argv[0].c_str(), argv.size() > 1 ? " " : "",
        argv.size() > 1 ? argv[1].c_str() : "");
    return winlaunch_spawn(argv) ? 0 : 1;
}

static const char *winlaunch_guest_string(uaecptr a)
{
    if (!a || !valid_address(a, 2)) {
        return nullptr;
    }
    return (const char *)get_real_address(a);
}

static uae_u32 REGPARAM2 unix_ahi_demux(TrapContext *ctx)
{
    const uae_u32 opcode = m68k_dreg(regs, 0);
    if (!currprefs.native_code) {
        return 0;
    }
    switch (opcode) {
    case 100: { /* open dll: a0 = name */
        const char *name = winlaunch_guest_string(m68k_areg(regs, 0));
        if (!name) {
            return 0;
        }
        const char *base = strrchr(name, '/');
        if (!base) {
            base = strrchr(name, '\\');
        }
        base = base ? base + 1 : name;
        if (!strcasecmp(base, "winlaunch.alib")) {
            return UNIX_FAKE_WINLAUNCH;
        }
        write_log(_T("native open '%s': not supported on Unix\n"), name);
        return 0;
    }
    case 101: { /* get symbol: d1 = handle, a0 = name */
        const char *name = winlaunch_guest_string(m68k_areg(regs, 0));
        if (m68k_dreg(regs, 1) == UNIX_FAKE_WINLAUNCH && name && !strcasecmp(name, "_launch")) {
            return UNIX_WINLAUNCH_FUNC;
        }
        return 0;
    }
    case 102: /* exec: a0 = function, d1 = file, d2 = parameters, d3 = show mode */
        if (m68k_areg(regs, 0) == UNIX_WINLAUNCH_FUNC) {
            const char *file = winlaunch_guest_string(m68k_dreg(regs, 1));
            if (!file) {
                return 0;
            }
            return winlaunch_launch(file, winlaunch_guest_string(m68k_dreg(regs, 2)));
        }
        return 0;
    case 103: /* close dll */
        return 0;
    default:
        return 0;
    }
}

void unix_install_ahi_trap(void)
{
    if (!uae_boot_rom_type) {
        return;
    }
    uaecptr a = here();
    org(rtarea_base + 0xFFC0);
    calltrap(deftrapres(unix_ahi_demux, 0, _T("ahi_winuae")));
    dw(RTS);
    org(a);
}
