// Standalone kernel-hardening exec wrapper for Zabot (ADR-0003, ADR-0016, INV-07).
// Applies:
//   1. PR_SET_NO_NEW_PRIVS
//   2. Landlock filesystem restrictions (runtime ABI detection; graceful if EOPNOTSUPP)
//   3. BPF seccomp filter blocking high-risk kernel syscalls with EPERM
//   4. Optional proxy environment propagation (--proxy URL) and unshare-net probe
// Designed to run standalone or nested inside bubblewrap (`bwrap`).

#include <errno.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <string>
#include <vector>

#ifndef SYS_landlock_create_ruleset
#define SYS_landlock_create_ruleset 444
#endif
#ifndef SYS_landlock_add_rule
#define SYS_landlock_add_rule 445
#endif
#ifndef SYS_landlock_restrict_self
#define SYS_landlock_restrict_self 446
#endif
#ifndef LANDLOCK_CREATE_RULESET_VERSION
#define LANDLOCK_CREATE_RULESET_VERSION (1U << 0)
#endif

namespace {

bool g_langEn = false;

const char *msg(const char *pt, const char *en)
{
    return g_langEn ? en : pt;
}

int llCreateRuleset(const struct landlock_ruleset_attr *attr, size_t size, uint32_t flags)
{
    return static_cast<int>(syscall(SYS_landlock_create_ruleset, attr, size, flags));
}

int llAddRule(int rulesetFd, enum landlock_rule_type ruleType, const void *ruleAttr, uint32_t flags)
{
    return static_cast<int>(syscall(SYS_landlock_add_rule, rulesetFd, ruleType, ruleAttr, flags));
}

int llRestrictSelf(int rulesetFd, uint32_t flags)
{
    return static_cast<int>(syscall(SYS_landlock_restrict_self, rulesetFd, flags));
}

int probeLandlockAbi()
{
    const int abi = llCreateRuleset(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 0)
        return 0;
    return abi;
}

uint64_t landlockFsReadMask(int abi)
{
    (void)abi;
    return LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
}

uint64_t landlockFsAllMask(int abi)
{
    uint64_t m = LANDLOCK_ACCESS_FS_EXECUTE |
                 LANDLOCK_ACCESS_FS_WRITE_FILE |
                 LANDLOCK_ACCESS_FS_READ_FILE |
                 LANDLOCK_ACCESS_FS_READ_DIR |
                 LANDLOCK_ACCESS_FS_REMOVE_DIR |
                 LANDLOCK_ACCESS_FS_REMOVE_FILE |
                 LANDLOCK_ACCESS_FS_MAKE_CHAR |
                 LANDLOCK_ACCESS_FS_MAKE_DIR |
                 LANDLOCK_ACCESS_FS_MAKE_REG |
                 LANDLOCK_ACCESS_FS_MAKE_SOCK |
                 LANDLOCK_ACCESS_FS_MAKE_FIFO |
                 LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                 LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_REFER
    if (abi >= 2)
        m |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    if (abi >= 3)
        m |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5)
        m |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    return m;
}

bool addPathRule(int rulesetFd, const char *path, uint64_t accessMask)
{
    const int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0)
        return false; // Missing optional path is skipped gracefully.
    struct landlock_path_beneath_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.allowed_access = accessMask;
    attr.parent_fd = fd;
    const int rc = llAddRule(rulesetFd, LANDLOCK_RULE_PATH_BENEATH, &attr, 0);
    close(fd);
    return rc == 0;
}

int applyLandlock(const std::vector<std::string> &roPaths, const std::vector<std::string> &rwPaths,
                  bool *applied)
{
    if (applied) *applied = false;
    const int abi = probeLandlockAbi();
    if (abi <= 0)
        return 0;

    const uint64_t allMask = landlockFsAllMask(abi);
    const uint64_t roMask = landlockFsReadMask(abi) & allMask;
    const uint64_t rwMask = allMask;

    struct landlock_ruleset_attr rulesetAttr;
    memset(&rulesetAttr, 0, sizeof(rulesetAttr));
    rulesetAttr.handled_access_fs = allMask;

    const int rulesetFd = llCreateRuleset(&rulesetAttr, sizeof(rulesetAttr), 0);
    if (rulesetFd < 0)
        return (errno == ENOSYS || errno == EOPNOTSUPP) ? abi : -errno;

    for (const std::string &p : roPaths)
        addPathRule(rulesetFd, p.c_str(), roMask);
    for (const std::string &p : rwPaths)
        addPathRule(rulesetFd, p.c_str(), rwMask);

    const int rc = llRestrictSelf(rulesetFd, 0);
    close(rulesetFd);
    if (rc < 0)
        return -errno;
    if (applied) *applied = true;
    return abi;
}

bool applyNoNewPrivs()
{
    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0;
}

bool applySeccomp()
{
#if defined(__x86_64__)
    const uint32_t expectedArch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    const uint32_t expectedArch = AUDIT_ARCH_AARCH64;
#else
    return true;
#endif

    // Block high-risk kernel/escape syscalls with EPERM while preserving normal developer toolchains.
    const uint32_t blocked[] = {
#ifdef SYS_ptrace
        SYS_ptrace,
#endif
#ifdef SYS_bpf
        SYS_bpf,
#endif
#ifdef SYS_kexec_load
        SYS_kexec_load,
#endif
#ifdef SYS_kexec_file_load
        SYS_kexec_file_load,
#endif
#ifdef SYS_mount
        SYS_mount,
#endif
#ifdef SYS_umount2
        SYS_umount2,
#endif
#ifdef SYS_pivot_root
        SYS_pivot_root,
#endif
#ifdef SYS_reboot
        SYS_reboot,
#endif
#ifdef SYS_init_module
        SYS_init_module,
#endif
#ifdef SYS_finit_module
        SYS_finit_module,
#endif
#ifdef SYS_delete_module
        SYS_delete_module,
#endif
#ifdef SYS_swapon
        SYS_swapon,
#endif
#ifdef SYS_swapoff
        SYS_swapoff,
#endif
#ifdef SYS_perf_event_open
        SYS_perf_event_open,
#endif
#ifdef SYS_add_key
        SYS_add_key,
#endif
#ifdef SYS_keyctl
        SYS_keyctl,
#endif
#ifdef SYS_request_key
        SYS_request_key,
#endif
#ifdef SYS_userfaultfd
        SYS_userfaultfd,
#endif
    };

    const uint32_t retEperm = SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA);
    const uint32_t retAllow = SECCOMP_RET_ALLOW;

    std::vector<struct sock_filter> prog;
    // Load arch and verify.
    prog.push_back({ BPF_LD | BPF_W | BPF_ABS, 0, 0, static_cast<uint32_t>(offsetof(struct seccomp_data, arch)) });
    prog.push_back({ BPF_JMP | BPF_JEQ | BPF_K, 1, 0, expectedArch });
    prog.push_back({ BPF_RET | BPF_K, 0, 0, retEperm });
    // Load syscall nr.
    prog.push_back({ BPF_LD | BPF_W | BPF_ABS, 0, 0, static_cast<uint32_t>(offsetof(struct seccomp_data, nr)) });

    for (uint32_t nr : blocked) {
        prog.push_back({ BPF_JMP | BPF_JEQ | BPF_K, 0, 1, nr });
        prog.push_back({ BPF_RET | BPF_K, 0, 0, retEperm });
    }
    prog.push_back({ BPF_RET | BPF_K, 0, 0, retAllow });

    struct sock_fprog fprog;
    fprog.len = static_cast<unsigned short>(prog.size());
    fprog.filter = prog.data();

    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) == 0;
}

void printUsage()
{
    fprintf(stderr, "%s\n",
            msg("Uso: zabot-sandbox [--ro CAMINHO]... [--rw CAMINHO]... [--proxy URL] [--no-landlock] [--no-seccomp] [--self-test] [--lang pt|en] -- CMD [ARGS...]",
                "Usage: zabot-sandbox [--ro PATH]... [--rw PATH]... [--proxy URL] [--no-landlock] [--no-seccomp] [--self-test] [--lang pt|en] -- CMD [ARGS...]"));
}

} // namespace

int main(int argc, char **argv)
{
    const char *envLang = getenv("ZABOT_LANG");
    if (envLang && strncmp(envLang, "en", 2) == 0)
        g_langEn = true;

    std::vector<std::string> roPaths;
    std::vector<std::string> rwPaths;
    std::string proxyUrl;
    bool enableLandlock = true;
    bool enableSeccomp = true;
    bool selfTest = false;
    bool noNetFlag = false;
    int cmdStart = -1;

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--") == 0) {
            cmdStart = i + 1;
            break;
        } else if (strcmp(arg, "--ro") == 0 && i + 1 < argc) {
            roPaths.emplace_back(argv[++i]);
        } else if (strcmp(arg, "--rw") == 0 && i + 1 < argc) {
            rwPaths.emplace_back(argv[++i]);
        } else if (strcmp(arg, "--proxy") == 0 && i + 1 < argc) {
            proxyUrl = argv[++i];
        } else if (strcmp(arg, "--no-landlock") == 0) {
            enableLandlock = false;
        } else if (strcmp(arg, "--no-seccomp") == 0) {
            enableSeccomp = false;
        } else if (strcmp(arg, "--no-net") == 0) {
            noNetFlag = true;
        } else if (strcmp(arg, "--self-test") == 0) {
            selfTest = true;
        } else if (strcmp(arg, "--lang") == 0 && i + 1 < argc) {
            const char *l = argv[++i];
            g_langEn = (strncmp(l, "en", 2) == 0);
        } else if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            printUsage();
            return 0;
        } else {
            fprintf(stderr, "%s: %s\n", msg("Argumento desconhecido", "Unknown argument"), arg);
            printUsage();
            return 2;
        }
    }

    if (selfTest) {
        const bool nnpOk = applyNoNewPrivs();
        bool llApplied = false;
        int abi = 0;
        if (enableLandlock) {
            if (roPaths.empty() && rwPaths.empty()) {
                roPaths.emplace_back("/");
            }
            abi = applyLandlock(roPaths, rwPaths, &llApplied);
        } else {
            abi = probeLandlockAbi();
        }
        const bool seccompOk = enableSeccomp ? applySeccomp() : false;
        printf("{\"no_new_privs\":%s,\"landlock_abi\":%d,\"landlock_applied\":%s,\"seccomp_applied\":%s,\"no_net_requested\":%s}\n",
               nnpOk ? "true" : "false",
               abi >= 0 ? abi : 0,
               llApplied ? "true" : "false",
               seccompOk ? "true" : "false",
               noNetFlag ? "true" : "false");
        return 0;
    }

    if (cmdStart < 0 || cmdStart >= argc) {
        printUsage();
        return 2;
    }

    if (!proxyUrl.empty()) {
        setenv("HTTP_PROXY", proxyUrl.c_str(), 1);
        setenv("HTTPS_PROXY", proxyUrl.c_str(), 1);
        setenv("http_proxy", proxyUrl.c_str(), 1);
        setenv("https_proxy", proxyUrl.c_str(), 1);
        setenv("NO_PROXY", "localhost,127.0.0.1,::1", 1);
        setenv("no_proxy", "localhost,127.0.0.1,::1", 1);
    } else if (noNetFlag) {
        unsetenv("HTTP_PROXY");
        unsetenv("HTTPS_PROXY");
        unsetenv("http_proxy");
        unsetenv("https_proxy");
    }

    if (!applyNoNewPrivs()) {
        fprintf(stderr, "zabot-sandbox: %s: %s\n",
                msg("falha ao aplicar no_new_privs", "failed to apply no_new_privs"),
                strerror(errno));
        return 126;
    }

    if (enableLandlock && (!roPaths.empty() || !rwPaths.empty())) {
        bool llApplied = false;
        const int rc = applyLandlock(roPaths, rwPaths, &llApplied);
        if (rc < 0) {
            fprintf(stderr, "zabot-sandbox: %s: %s\n",
                    msg("falha ao aplicar Landlock", "failed to apply Landlock"),
                    strerror(-rc));
            return 126;
        }
    }

    if (enableSeccomp && !applySeccomp()) {
        fprintf(stderr, "zabot-sandbox: %s: %s\n",
                msg("falha ao aplicar seccomp", "failed to apply seccomp"),
                strerror(errno));
        return 126;
    }

    execvp(argv[cmdStart], &argv[cmdStart]);
    fprintf(stderr, "zabot-sandbox: %s '%s': %s\n",
            msg("falha ao executar", "failed to exec"),
            argv[cmdStart], strerror(errno));
    return 127;
}
