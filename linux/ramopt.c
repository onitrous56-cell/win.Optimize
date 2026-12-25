/*
 * ramopt - Lightweight Zero-Dependency Cross-Distro Linux RAM Optimizer
 *
 * Pure C (libc + POSIX/Linux APIs only). No Qt, GTK, or external libraries.
 * Works across KDE Plasma, Q4OS Trinity/XFCE, Ubuntu GNOME, and Linux Mint
 * Cinnamon/MATE on both x86_64 (amd64) and i386/i686 (32-bit) systems.
 *
 * Build:
 *   gcc -O2 -Wall -Wextra -o ramopt linux/ramopt.c
 */

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#define RAMOPT_VERSION      "1.0.0"
#define SYSCTL_CONF_PATH    "/etc/sysctl.d/99-ramopt.conf"
#define BACKUP_DIR          "/var/lib/ramopt"
#define BACKUP_CONF_PATH    "/var/lib/ramopt/backup.conf"
#define PROC_MEMINFO        "/proc/meminfo"
#define PROC_SWAPS          "/proc/swaps"
#define PROC_DROP_CACHES    "/proc/sys/vm/drop_caches"
#define OS_RELEASE_PATH     "/etc/os-release"

/* Tier thresholds match WinRamOptimizer (allowing for iGPU/firmware reservation). */
#define TIER_ULTRA_LOW_MIB  2304ULL /* <= 2.25 GiB */
#define TIER_LOW_MIB        4608ULL /* <= 4.50 GiB */

#define MAX_SWAP_DEVS       16
#define MAX_VALUE_LEN       128
#define MAX_LINE_LEN        512
#define MAX_PATH_BUF        256

typedef enum {
    TIER_ULTRA_LOW = 0,
    TIER_LOW = 1,
    TIER_STANDARD = 2
} RamTier;

typedef enum {
    SVC_SCOPE_SYSTEM = 0,
    SVC_SCOPE_USER = 1
} ServiceScope;

typedef struct {
    char filename[MAX_PATH_BUF];
    char type[32];
    uint64_t size_kb;
    uint64_t used_kb;
    int priority;
    int is_zram;
} SwapDevice;

typedef struct {
    uint64_t mem_total_kb;
    uint64_t mem_free_kb;
    uint64_t mem_avail_kb;
    uint64_t mem_used_kb;
    uint64_t buffers_kb;
    uint64_t cached_kb;
    uint64_t swap_total_kb;
    uint64_t swap_free_kb;
    uint64_t swap_used_kb;
    int has_mem_available;
    int has_zram;
    int zram_count;
    uint64_t zram_total_kb;
    uint64_t zram_used_kb;
    int swap_count;
    SwapDevice swaps[MAX_SWAP_DEVS];
} MemInfo;

typedef struct {
    const char *key;
    const char *proc_path;
    int target_ultra;
    int target_low;
    int target_std;
    int zram_ultra;
    int zram_low;
    int zram_std;
    int only_when_zram;
    const char *reason;
} SysctlRule;

typedef struct {
    const char *unit;
    const char *alt_unit;
    const char *display_name;
    ServiceScope scope;
    int max_disable_tier; /* Disable recommendation for tier <= this, or -1 = never auto-disable */
    const char *note;
    const char *user_hint;
} ServiceRule;

typedef struct {
    int exists;
    char resolved_unit[64];
    char enabled_state[32];
    char active_state[32];
} ServiceStatus;

/* Safe sysctl profile rules (every modified key is backed up and restored). */
static const SysctlRule SYSCTL_RULES[] = {
    {
        "vm.swappiness",
        "/proc/sys/vm/swappiness",
        20, 15, 10,
        100, 80, 60,
        0,
        "Balances RAM reclaim vs swap (higher with zram, lower on disk swap)"
    },
    {
        "vm.vfs_cache_pressure",
        "/proc/sys/vm/vfs_cache_pressure",
        150, 120, 100,
        150, 120, 100,
        0,
        "Reclaims inode/dentry cache faster on lower-RAM systems"
    },
    {
        "vm.dirty_background_ratio",
        "/proc/sys/vm/dirty_background_ratio",
        5, 5, 5,
        5, 5, 5,
        0,
        "Starts background disk writeback earlier to prevent RAM spikes"
    },
    {
        "vm.dirty_ratio",
        "/proc/sys/vm/dirty_ratio",
        10, 15, 15,
        10, 15, 15,
        0,
        "Caps dirty page buffer ratio before synchronous writeback"
    },
    {
        "vm.page-cluster",
        "/proc/sys/vm/page-cluster",
        3, 3, 3,
        0, 0, 0,
        1,
        "Disables swap readahead for low-latency zram random access"
    }
};

static const size_t NUM_SYSCTL_RULES = sizeof(SYSCTL_RULES) / sizeof(SYSCTL_RULES[0]);

/* Optional non-essential services checked safely across Ubuntu, Mint, Plasma, and Q4OS. */
static const ServiceRule SERVICE_RULES[] = {
    {
        "cups-browsed.service",
        NULL,
        "CUPS Network Printer Browser",
        SVC_SCOPE_SYSTEM,
        TIER_LOW,
        "Auto-discovers remote printers; local printing via CUPS remains available",
        NULL
    },
    {
        "ModemManager.service",
        NULL,
        "Mobile Broadband Modem Manager",
        SVC_SCOPE_SYSTEM,
        TIER_LOW,
        "Only needed for 3G/4G/LTE cellular modems (not Wi-Fi or Ethernet)",
        NULL
    },
    {
        "bluetooth.service",
        NULL,
        "Bluetooth Daemon",
        SVC_SCOPE_SYSTEM,
        TIER_ULTRA_LOW,
        "Skip if using Bluetooth keyboard, mouse, or audio devices",
        NULL
    },
    {
        "tracker-miner-fs-3.service",
        "tracker-miner-fs.service",
        "GNOME Tracker File Indexer",
        SVC_SCOPE_USER,
        -1,
        "User-session indexer (Ubuntu GNOME); left untouched by root apply",
        "systemctl --user mask --now tracker-miner-fs-3.service"
    },
    {
        "kde-baloo.service",
        "baloo.service",
        "KDE Plasma Baloo File Indexer",
        SVC_SCOPE_USER,
        -1,
        "User-session indexer (KDE Plasma); left untouched by root apply",
        "balooctl6 disable || balooctl disable"
    }
};

static const size_t NUM_SERVICE_RULES = sizeof(SERVICE_RULES) / sizeof(SERVICE_RULES[0]);

static void trim_newline(char *s) {
    size_t len;
    if (!s) {
        return;
    }
    len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ' || s[len - 1] == '\t')) {
        s[len - 1] = '\0';
        len--;
    }
}

static void copy_str(char *dst, size_t dst_size, const char *src) {
    size_t len;
    if (!dst || dst_size == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= dst_size) {
        len = dst_size - 1;
    }
    if (len > 0) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

static int file_exists(const char *path) {
    struct stat st;
    return (path && stat(path, &st) == 0);
}

static int read_first_line(const char *path, char *buf, size_t buf_size) {
    FILE *fp;
    if (!path || !buf || buf_size == 0) {
        return -1;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return -1;
    }
    if (!fgets(buf, (int)buf_size, fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    trim_newline(buf);
    return 0;
}

static int write_text_file(const char *path, const char *content) {
    int fd;
    size_t total;
    size_t written = 0;

    if (!path || !content) {
        return -1;
    }
    fd = open(path, O_WRONLY | O_TRUNC);
    if (fd < 0) {
        return -1;
    }
    total = strlen(content);
    while (written < total) {
        ssize_t n = write(fd, content + written, total - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return -1;
        }
        written += (size_t)n;
    }
    if (close(fd) != 0) {
        return -1;
    }
    return 0;
}

static int read_sysctl_value(const SysctlRule *rule, char *buf, size_t buf_size) {
    return read_first_line(rule->proc_path, buf, buf_size);
}

static int write_sysctl_value(const char *proc_path, const char *value) {
    char payload[MAX_VALUE_LEN];
    snprintf(payload, sizeof(payload), "%s\n", value);
    return write_text_file(proc_path, payload);
}

static int get_sysctl_target(const SysctlRule *rule, RamTier tier, int has_zram) {
    if (has_zram) {
        if (tier == TIER_ULTRA_LOW) {
            return rule->zram_ultra;
        }
        if (tier == TIER_LOW) {
            return rule->zram_low;
        }
        return rule->zram_std;
    }
    if (tier == TIER_ULTRA_LOW) {
        return rule->target_ultra;
    }
    if (tier == TIER_LOW) {
        return rule->target_low;
    }
    return rule->target_std;
}

static const char *tier_name(RamTier tier) {
    switch (tier) {
        case TIER_ULTRA_LOW:
            return "Ultra-Low (<= 2 GB)";
        case TIER_LOW:
            return "Low (<= 4 GB)";
        case TIER_STANDARD:
        default:
            return "Standard (8 GB+)";
    }
}

static RamTier classify_ram_tier(uint64_t mem_total_kb) {
    uint64_t mem_mib = mem_total_kb / 1024ULL;
    if (mem_mib <= TIER_ULTRA_LOW_MIB) {
        return TIER_ULTRA_LOW;
    }
    if (mem_mib <= TIER_LOW_MIB) {
        return TIER_LOW;
    }
    return TIER_STANDARD;
}

static const char *arch_label(const char *machine) {
    if (!machine) {
        return "unknown";
    }
    if (strcmp(machine, "x86_64") == 0) {
        return "x86_64 (64-bit / amd64)";
    }
    if (strcmp(machine, "i386") == 0 || strcmp(machine, "i486") == 0 ||
        strcmp(machine, "i586") == 0 || strcmp(machine, "i686") == 0) {
        return "i386/i686 (32-bit)";
    }
    return machine;
}

static void read_os_name(char *buf, size_t buf_size) {
    FILE *fp;
    char line[MAX_LINE_LEN];

    copy_str(buf, buf_size, "Linux");
    fp = fopen(OS_RELEASE_PATH, "r");
    if (!fp) {
        return;
    }
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "PRETTY_NAME=", 12) == 0) {
            char *val = line + 12;
            size_t len;
            trim_newline(val);
            if (*val == '"') {
                val++;
            }
            len = strlen(val);
            if (len > 0 && val[len - 1] == '"') {
                val[len - 1] = '\0';
            }
            if (*val != '\0') {
                copy_str(buf, buf_size, val);
            }
            break;
        }
    }
    fclose(fp);
}

static void format_kb(uint64_t kb, char *buf, size_t buf_size) {
    double mib = (double)kb / 1024.0;
    if (mib >= 1024.0) {
        snprintf(buf, buf_size, "%.2f GiB", mib / 1024.0);
    } else {
        snprintf(buf, buf_size, "%.0f MiB", mib);
    }
}

static int parse_meminfo(MemInfo *info) {
    FILE *fp;
    char line[MAX_LINE_LEN];

    memset(info, 0, sizeof(*info));

    fp = fopen(PROC_MEMINFO, "r");
    if (!fp) {
        return -1;
    }
    while (fgets(line, sizeof(line), fp)) {
        char key[64];
        unsigned long long val = 0;
        if (sscanf(line, "%63[^:]: %llu kB", key, &val) == 2) {
            if (strcmp(key, "MemTotal") == 0) {
                info->mem_total_kb = (uint64_t)val;
            } else if (strcmp(key, "MemFree") == 0) {
                info->mem_free_kb = (uint64_t)val;
            } else if (strcmp(key, "MemAvailable") == 0) {
                info->mem_avail_kb = (uint64_t)val;
                info->has_mem_available = 1;
            } else if (strcmp(key, "Buffers") == 0) {
                info->buffers_kb = (uint64_t)val;
            } else if (strcmp(key, "Cached") == 0) {
                info->cached_kb = (uint64_t)val;
            } else if (strcmp(key, "SwapTotal") == 0) {
                info->swap_total_kb = (uint64_t)val;
            } else if (strcmp(key, "SwapFree") == 0) {
                info->swap_free_kb = (uint64_t)val;
            }
        }
    }
    fclose(fp);

    if (!info->has_mem_available) {
        info->mem_avail_kb = info->mem_free_kb + info->buffers_kb + info->cached_kb;
        if (info->mem_avail_kb > info->mem_total_kb) {
            info->mem_avail_kb = info->mem_total_kb;
        }
    }
    if (info->mem_total_kb > info->mem_avail_kb) {
        info->mem_used_kb = info->mem_total_kb - info->mem_avail_kb;
    }
    if (info->swap_total_kb > info->swap_free_kb) {
        info->swap_used_kb = info->swap_total_kb - info->swap_free_kb;
    }

    /* Parse /proc/swaps to detect zram and individual swap devices. */
    fp = fopen(PROC_SWAPS, "r");
    if (fp) {
        int line_no = 0;
        while (fgets(line, sizeof(line), fp)) {
            SwapDevice dev;
            unsigned long long sz = 0;
            unsigned long long used = 0;
            if (line_no++ == 0) {
                continue; /* Header */
            }
            memset(&dev, 0, sizeof(dev));
            if (sscanf(line, "%255s %31s %llu %llu %d",
                       dev.filename, dev.type, &sz, &used, &dev.priority) == 5) {
                dev.size_kb = (uint64_t)sz;
                dev.used_kb = (uint64_t)used;
                if (strstr(dev.filename, "zram") != NULL) {
                    dev.is_zram = 1;
                    info->has_zram = 1;
                    info->zram_count++;
                    info->zram_total_kb += dev.size_kb;
                    info->zram_used_kb += dev.used_kb;
                }
                if (info->swap_count < MAX_SWAP_DEVS) {
                    info->swaps[info->swap_count++] = dev;
                }
            }
        }
        fclose(fp);
    }

    return 0;
}

static int find_in_path(const char *cmd) {
    const char *path_env;
    char *copy;
    char *dir;
    char full[MAX_PATH_BUF];

    if (!cmd) {
        return 0;
    }
    path_env = getenv("PATH");
    if (!path_env) {
        path_env = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    }
    copy = strdup(path_env);
    if (!copy) {
        return 0;
    }
    for (dir = strtok(copy, ":"); dir != NULL; dir = strtok(NULL, ":")) {
        if (*dir == '\0') {
            continue;
        }
        snprintf(full, sizeof(full), "%s/%s", dir, cmd);
        if (access(full, X_OK) == 0) {
            free(copy);
            return 1;
        }
    }
    free(copy);
    return 0;
}

static int has_systemctl(void) {
    static int cached = -1;
    if (cached < 0) {
        cached = find_in_path("systemctl");
    }
    return cached;
}

static int is_systemd_booted(void) {
    return file_exists("/run/systemd/system");
}

/* Run argv directly (no shell) and optionally capture stdout first line. */
static int run_cmd_capture(char *const argv[], char *out, size_t out_size) {
    int pipefd[2] = { -1, -1 };
    pid_t pid;
    int status = 0;

    if (out && out_size > 0) {
        out[0] = '\0';
        if (pipe(pipefd) != 0) {
            return -1;
        }
    }

    pid = fork();
    if (pid < 0) {
        if (pipefd[0] >= 0) {
            close(pipefd[0]);
            close(pipefd[1]);
        }
        return -1;
    }

    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (!(out && out_size > 0)) {
                dup2(devnull, STDOUT_FILENO);
            }
            close(devnull);
        }
        if (pipefd[1] >= 0) {
            dup2(pipefd[1], STDOUT_FILENO);
            close(pipefd[0]);
            close(pipefd[1]);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    if (pipefd[1] >= 0) {
        ssize_t total = 0;
        close(pipefd[1]);
        while (total < (ssize_t)(out_size - 1)) {
            ssize_t n = read(pipefd[0], out + total, out_size - 1 - (size_t)total);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (n == 0) {
                break;
            }
            total += n;
        }
        out[total] = '\0';
        close(pipefd[0]);
        /* Keep first line only. */
        {
            char *nl = strchr(out, '\n');
            if (nl) {
                *nl = '\0';
            }
            trim_newline(out);
        }
    }

    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

static int user_unit_file_exists(const char *unit) {
    static const char *const user_dirs[] = {
        "/etc/systemd/user",
        "/usr/local/lib/systemd/user",
        "/usr/lib/systemd/user",
        "/lib/systemd/user"
    };
    char path[MAX_PATH_BUF];
    size_t i;

    if (!unit) {
        return 0;
    }
    for (i = 0; i < sizeof(user_dirs) / sizeof(user_dirs[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", user_dirs[i], unit);
        if (file_exists(path)) {
            return 1;
        }
    }
    return 0;
}

static int probe_system_unit(const char *unit, ServiceStatus *st) {
    char load_state[64];
    char *argv_load[] = { "systemctl", "show", "-p", "LoadState", "--value", (char *)unit, NULL };
    char *argv_en[]   = { "systemctl", "is-enabled", (char *)unit, NULL };
    char *argv_act[]  = { "systemctl", "is-active", (char *)unit, NULL };

    if (!has_systemctl() || !unit || !is_systemd_booted()) {
        return 0;
    }
    if (run_cmd_capture(argv_load, load_state, sizeof(load_state)) != 0) {
        return 0;
    }
    if (load_state[0] == '\0' || strcmp(load_state, "not-found") == 0) {
        return 0;
    }

    st->exists = 1;
    copy_str(st->resolved_unit, sizeof(st->resolved_unit), unit);

    if (run_cmd_capture(argv_en, st->enabled_state, sizeof(st->enabled_state)) < 0 ||
        st->enabled_state[0] == '\0') {
        copy_str(st->enabled_state, sizeof(st->enabled_state), "unknown");
    }
    if (run_cmd_capture(argv_act, st->active_state, sizeof(st->active_state)) < 0 ||
        st->active_state[0] == '\0') {
        copy_str(st->active_state, sizeof(st->active_state), "unknown");
    }
    return 1;
}

static void detect_service(const ServiceRule *rule, ServiceStatus *st) {
    memset(st, 0, sizeof(*st));

    if (rule->scope == SVC_SCOPE_SYSTEM) {
        if (probe_system_unit(rule->unit, st)) {
            return;
        }
        if (rule->alt_unit && probe_system_unit(rule->alt_unit, st)) {
            return;
        }
        return;
    }

    /* User-scope unit detection (works even when invoked as root without D-Bus). */
    if (user_unit_file_exists(rule->unit)) {
        st->exists = 1;
        copy_str(st->resolved_unit, sizeof(st->resolved_unit), rule->unit);
        copy_str(st->enabled_state, sizeof(st->enabled_state), "user-unit");
        copy_str(st->active_state, sizeof(st->active_state), "per-session");
        return;
    }
    if (rule->alt_unit && user_unit_file_exists(rule->alt_unit)) {
        st->exists = 1;
        copy_str(st->resolved_unit, sizeof(st->resolved_unit), rule->alt_unit);
        copy_str(st->enabled_state, sizeof(st->enabled_state), "user-unit");
        copy_str(st->active_state, sizeof(st->active_state), "per-session");
        return;
    }
    /* Fallback: check system scope in case a distro packaged it as a system unit. */
    if (probe_system_unit(rule->unit, st)) {
        return;
    }
    if (rule->alt_unit && probe_system_unit(rule->alt_unit, st)) {
        return;
    }
}

static int service_is_recommended_disable(const ServiceRule *rule, RamTier tier, const ServiceStatus *st) {
    if (!st->exists || rule->scope != SVC_SCOPE_SYSTEM || rule->max_disable_tier < 0) {
        return 0;
    }
    if ((int)tier > (int)rule->max_disable_tier) {
        return 0;
    }
    if (strcmp(st->enabled_state, "enabled") == 0 ||
        strcmp(st->enabled_state, "enabled-runtime") == 0 ||
        strcmp(st->active_state, "active") == 0) {
        return 1;
    }
    return 0;
}

static int ensure_root(const char *flag) {
    if (geteuid() != 0) {
        fprintf(stderr, "Error: %s requires root privileges.\n", flag);
        fprintf(stderr, "Run with: sudo ramopt %s  (or pkexec ramopt %s)\n", flag, flag);
        return -1;
    }
    return 0;
}

static int ensure_backup_dir(void) {
    struct stat st;
    if (stat(BACKUP_DIR, &st) == 0) {
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(BACKUP_DIR, 0755) != 0) {
        perror("mkdir " BACKUP_DIR);
        return -1;
    }
    return 0;
}

static int cmd_status(void) {
    MemInfo mem;
    struct utsname uts;
    char os_name[128];
    char total_s[32], used_s[32], avail_s[32], free_s[32];
    char swap_tot_s[32], swap_used_s[32], zram_tot_s[32], zram_used_s[32];
    RamTier tier;
    double used_pct = 0.0;
    double swap_pct = 0.0;
    size_t i;

    if (parse_meminfo(&mem) != 0) {
        perror("Failed to read " PROC_MEMINFO);
        return 1;
    }
    memset(&uts, 0, sizeof(uts));
    if (uname(&uts) != 0) {
        copy_str(uts.machine, sizeof(uts.machine), "unknown");
        copy_str(uts.release, sizeof(uts.release), "unknown");
    }
    read_os_name(os_name, sizeof(os_name));
    tier = classify_ram_tier(mem.mem_total_kb);

    if (mem.mem_total_kb > 0) {
        used_pct = ((double)mem.mem_used_kb * 100.0) / (double)mem.mem_total_kb;
    }
    if (mem.swap_total_kb > 0) {
        swap_pct = ((double)mem.swap_used_kb * 100.0) / (double)mem.swap_total_kb;
    }

    format_kb(mem.mem_total_kb, total_s, sizeof(total_s));
    format_kb(mem.mem_used_kb, used_s, sizeof(used_s));
    format_kb(mem.mem_avail_kb, avail_s, sizeof(avail_s));
    format_kb(mem.mem_free_kb, free_s, sizeof(free_s));
    format_kb(mem.swap_total_kb, swap_tot_s, sizeof(swap_tot_s));
    format_kb(mem.swap_used_kb, swap_used_s, sizeof(swap_used_s));

    printf("ramopt %s - Linux RAM & System Optimizer\n", RAMOPT_VERSION);
    printf("==========================================\n");
    printf("OS / Distro   : %s\n", os_name);
    printf("Kernel        : %s\n", uts.release);
    printf("Architecture  : %s\n", arch_label(uts.machine));
    printf("RAM Tier      : %s\n", tier_name(tier));
    printf("Systemd Init  : %s\n", is_systemd_booted() ? "yes" : "no (sysctl tweaks only)");
    printf("\nMemory:\n");
    printf("  Total RAM   : %s (%llu kB)\n", total_s, (unsigned long long)mem.mem_total_kb);
    printf("  Used RAM    : %s (%.1f%%)\n", used_s, used_pct);
    printf("  Available   : %s (free: %s)\n", avail_s, free_s);
    if (mem.swap_total_kb > 0) {
        printf("  Swap Used   : %s / %s (%.1f%%)\n", swap_used_s, swap_tot_s, swap_pct);
    } else {
        printf("  Swap        : none active\n");
    }
    if (mem.has_zram) {
        format_kb(mem.zram_total_kb, zram_tot_s, sizeof(zram_tot_s));
        format_kb(mem.zram_used_kb, zram_used_s, sizeof(zram_used_s));
        printf("  zram Swap   : detected (%d device%s, %s / %s used)\n",
               mem.zram_count, mem.zram_count == 1 ? "" : "s", zram_used_s, zram_tot_s);
    } else {
        printf("  zram Swap   : not detected\n");
    }

    if (mem.swap_count > 0) {
        printf("\nSwap Devices (/proc/swaps):\n");
        for (i = 0; i < (size_t)mem.swap_count; i++) {
            char d_tot[32], d_used[32];
            format_kb(mem.swaps[i].size_kb, d_tot, sizeof(d_tot));
            format_kb(mem.swaps[i].used_kb, d_used, sizeof(d_used));
            printf("  %-24s %-9s %s / %s (prio %d)%s\n",
                   mem.swaps[i].filename,
                   mem.swaps[i].type,
                   d_used, d_tot,
                   mem.swaps[i].priority,
                   mem.swaps[i].is_zram ? " [zram]" : "");
        }
    }

    printf("\nCurrent VM Sysctl Values:\n");
    for (i = 0; i < NUM_SYSCTL_RULES; i++) {
        char cur[MAX_VALUE_LEN];
        if (read_sysctl_value(&SYSCTL_RULES[i], cur, sizeof(cur)) == 0) {
            printf("  %-26s = %s\n", SYSCTL_RULES[i].key, cur);
        }
    }

    printf("\nOptional Background Services:\n");
    for (i = 0; i < NUM_SERVICE_RULES; i++) {
        ServiceStatus st;
        detect_service(&SERVICE_RULES[i], &st);
        if (st.exists) {
            printf("  [FOUND]   %-28s (%s, %s)\n",
                   st.resolved_unit, st.enabled_state, st.active_state);
        } else {
            printf("  [absent]  %-28s\n", SERVICE_RULES[i].unit);
        }
    }

    printf("\nBackup State  : %s\n",
           file_exists(BACKUP_CONF_PATH) ? "present (/var/lib/ramopt/backup.conf)" : "none");
    printf("Config File   : %s\n",
           file_exists(SYSCTL_CONF_PATH) ? "active (/etc/sysctl.d/99-ramopt.conf)" : "not applied");
    return 0;
}

static int cmd_dry_run(void) {
    MemInfo mem;
    RamTier tier;
    size_t i;
    int sysctl_changes = 0;
    int service_changes = 0;

    if (parse_meminfo(&mem) != 0) {
        perror("Failed to read " PROC_MEMINFO);
        return 1;
    }
    tier = classify_ram_tier(mem.mem_total_kb);

    printf("ramopt %s --dry-run (no changes will be made)\n", RAMOPT_VERSION);
    printf("===============================================\n");
    printf("Detected Tier : %s\n", tier_name(tier));
    printf("zram Detected : %s\n", mem.has_zram ? "yes" : "no");
    printf("Backup File   : %s\n",
           file_exists(BACKUP_CONF_PATH)
               ? "already exists (first-write-wins: original baseline will be kept)"
               : "will be created at /var/lib/ramopt/backup.conf");
    printf("Sysctl Output : %s\n", SYSCTL_CONF_PATH);

    printf("\nRecommended sysctl tweaks:\n");
    for (i = 0; i < NUM_SYSCTL_RULES; i++) {
        const SysctlRule *r = &SYSCTL_RULES[i];
        char cur[MAX_VALUE_LEN];
        int target;

        if (r->only_when_zram && !mem.has_zram) {
            continue;
        }
        target = get_sysctl_target(r, tier, mem.has_zram);
        if (read_sysctl_value(r, cur, sizeof(cur)) != 0) {
            printf("  [SKIP]   %-26s (unreadable on this kernel)\n", r->key);
            continue;
        }
        if (atoi(cur) == target) {
            printf("  [OK]     %-26s %s (already optimal)\n", r->key, cur);
        } else {
            printf("  [CHANGE] %-26s %s -> %d  (%s)\n", r->key, cur, target, r->reason);
            sysctl_changes++;
        }
    }

    printf("\nOptional background service review:\n");
    for (i = 0; i < NUM_SERVICE_RULES; i++) {
        const ServiceRule *r = &SERVICE_RULES[i];
        ServiceStatus st;
        detect_service(r, &st);

        if (!st.exists) {
            printf("  [ABSENT] %-28s (not installed, skipped)\n", r->unit);
            continue;
        }
        if (r->scope == SVC_SCOPE_USER) {
            printf("  [USER]   %-28s detected (%s)\n", st.resolved_unit, r->note);
            if (r->user_hint && tier <= TIER_LOW) {
                printf("           Optional manual cmd: %s\n", r->user_hint);
            }
            continue;
        }
        if (service_is_recommended_disable(r, tier, &st)) {
            printf("  [DISABLE] %-27s currently %s/%s (%s)\n",
                   st.resolved_unit, st.enabled_state, st.active_state, r->note);
            service_changes++;
        } else if (r->max_disable_tier < 0 || (int)tier > (int)r->max_disable_tier) {
            printf("  [KEEP]   %-28s currently %s/%s (preserved for %s tier)\n",
                   st.resolved_unit, st.enabled_state, st.active_state, tier_name(tier));
        } else {
            printf("  [OK]     %-28s currently %s/%s\n",
                   st.resolved_unit, st.enabled_state, st.active_state);
        }
    }

    printf("\nSummary: %d sysctl change(s), %d system service change(s) planned.\n",
           sysctl_changes, service_changes);
    printf("Apply with: sudo ramopt --apply\n");
    return 0;
}

static int write_backup_file(const MemInfo *mem, RamTier tier, const ServiceStatus *statuses) {
    FILE *fp;
    size_t i;

    if (ensure_backup_dir() != 0) {
        return -1;
    }

    fp = fopen(BACKUP_CONF_PATH, "w");
    if (!fp) {
        perror("fopen " BACKUP_CONF_PATH);
        return -1;
    }

    fprintf(fp, "# ramopt backup (first-write-wins; do not edit manually)\n");
    fprintf(fp, "version=%s\n", RAMOPT_VERSION);
    fprintf(fp, "tier=%s\n", tier_name(tier));

    for (i = 0; i < NUM_SYSCTL_RULES; i++) {
        const SysctlRule *r = &SYSCTL_RULES[i];
        char cur[MAX_VALUE_LEN];
        if (r->only_when_zram && !mem->has_zram) {
            continue;
        }
        if (read_sysctl_value(r, cur, sizeof(cur)) == 0) {
            fprintf(fp, "sysctl.%s=%s\n", r->key, cur);
        }
    }

    for (i = 0; i < NUM_SERVICE_RULES; i++) {
        const ServiceRule *r = &SERVICE_RULES[i];
        const ServiceStatus *st = &statuses[i];
        if (r->scope == SVC_SCOPE_SYSTEM && st->exists) {
            fprintf(fp, "service.%s.enabled=%s\n", st->resolved_unit, st->enabled_state);
            fprintf(fp, "service.%s.active=%s\n", st->resolved_unit, st->active_state);
        }
    }

    if (fclose(fp) != 0) {
        perror("fclose " BACKUP_CONF_PATH);
        return -1;
    }
    chmod(BACKUP_CONF_PATH, 0644);
    return 0;
}

static int cmd_apply(void) {
    MemInfo mem;
    RamTier tier;
    ServiceStatus statuses[NUM_SERVICE_RULES];
    FILE *conf;
    size_t i;
    int had_backup = 0;
    int applied_sysctl = 0;
    int disabled_services = 0;
    int warnings = 0;

    if (ensure_root("--apply") != 0) {
        return 1;
    }
    if (parse_meminfo(&mem) != 0) {
        perror("Failed to read " PROC_MEMINFO);
        return 1;
    }
    tier = classify_ram_tier(mem.mem_total_kb);

    for (i = 0; i < NUM_SERVICE_RULES; i++) {
        detect_service(&SERVICE_RULES[i], &statuses[i]);
    }

    /* First-write-wins backup: never overwrite the original baseline. */
    if (file_exists(BACKUP_CONF_PATH)) {
        had_backup = 1;
        printf("Backup already exists at %s; keeping original baseline.\n", BACKUP_CONF_PATH);
    } else {
        if (write_backup_file(&mem, tier, statuses) != 0) {
            fprintf(stderr, "Error: failed to write backup file. Aborting without changes.\n");
            return 1;
        }
        printf("Saved original sysctl and service states to %s\n", BACKUP_CONF_PATH);
    }

    /* Write persistent sysctl configuration. */
    conf = fopen(SYSCTL_CONF_PATH, "w");
    if (!conf) {
        perror("Failed to write " SYSCTL_CONF_PATH);
        if (!had_backup) {
            unlink(BACKUP_CONF_PATH);
        }
        return 1;
    }
    fprintf(conf, "# Generated by ramopt %s\n", RAMOPT_VERSION);
    fprintf(conf, "# Tier: %s | zram: %s\n\n", tier_name(tier), mem.has_zram ? "yes" : "no");

    for (i = 0; i < NUM_SYSCTL_RULES; i++) {
        const SysctlRule *r = &SYSCTL_RULES[i];
        int target;
        char val_str[32];

        if (r->only_when_zram && !mem.has_zram) {
            continue;
        }
        if (!file_exists(r->proc_path)) {
            continue;
        }
        target = get_sysctl_target(r, tier, mem.has_zram);
        snprintf(val_str, sizeof(val_str), "%d", target);
        fprintf(conf, "# %s\n%s = %d\n", r->reason, r->key, target);

        if (write_sysctl_value(r->proc_path, val_str) == 0) {
            printf("  [SET]    %s = %d\n", r->key, target);
            applied_sysctl++;
        } else {
            fprintf(stderr, "  [WARN]   Failed to apply %s = %d: %s\n",
                    r->key, target, strerror(errno));
            warnings++;
        }
    }
    if (fclose(conf) != 0) {
        perror("fclose " SYSCTL_CONF_PATH);
        warnings++;
    }
    chmod(SYSCTL_CONF_PATH, 0644);

    /* Apply safe optional system service changes (only if present and systemd is running). */
    for (i = 0; i < NUM_SERVICE_RULES; i++) {
        const ServiceRule *r = &SERVICE_RULES[i];
        const ServiceStatus *st = &statuses[i];

        if (!st->exists) {
            continue;
        }
        if (r->scope == SVC_SCOPE_USER) {
            if (r->user_hint && tier <= TIER_LOW) {
                printf("  [INFO]   User unit %s detected; run as your user if desired: %s\n",
                       st->resolved_unit, r->user_hint);
            }
            continue;
        }
        if (!service_is_recommended_disable(r, tier, st)) {
            continue;
        }
        {
            char *argv_dis[] = { "systemctl", "disable", "--now", (char *)st->resolved_unit, NULL };
            if (run_cmd_capture(argv_dis, NULL, 0) == 0) {
                printf("  [STOP]   Disabled %s (%s)\n", st->resolved_unit, r->note);
                disabled_services++;
            } else {
                fprintf(stderr, "  [WARN]   Could not disable %s\n", st->resolved_unit);
                warnings++;
            }
        }
    }

    printf("\nApplied profile for %s: %d sysctl setting(s), %d service(s) disabled",
           tier_name(tier), applied_sysctl, disabled_services);
    if (warnings > 0) {
        printf(", %d warning(s)", warnings);
    }
    printf(".\n");
    printf("Restore defaults anytime with: sudo ramopt --restore\n");
    return 0;
}

static const SysctlRule *find_sysctl_rule(const char *key) {
    size_t i;
    for (i = 0; i < NUM_SYSCTL_RULES; i++) {
        if (strcmp(SYSCTL_RULES[i].key, key) == 0) {
            return &SYSCTL_RULES[i];
        }
    }
    return NULL;
}

typedef struct {
    char unit[64];
    char enabled_state[32];
    char active_state[32];
} SavedService;

static SavedService *find_or_add_saved_service(SavedService *arr, size_t *count, size_t max, const char *unit) {
    size_t i;
    for (i = 0; i < *count; i++) {
        if (strcmp(arr[i].unit, unit) == 0) {
            return &arr[i];
        }
    }
    if (*count >= max) {
        return NULL;
    }
    memset(&arr[*count], 0, sizeof(SavedService));
    copy_str(arr[*count].unit, sizeof(arr[*count].unit), unit);
    (*count)++;
    return &arr[*count - 1];
}

static int cmd_restore(void) {
    FILE *fp;
    char line[MAX_LINE_LEN];
    SavedService saved[16];
    size_t saved_count = 0;
    int restored_sysctl = 0;
    int restored_services = 0;
    int warnings = 0;
    size_t i;

    if (ensure_root("--restore") != 0) {
        return 1;
    }
    if (!file_exists(BACKUP_CONF_PATH)) {
        printf("No backup found at %s.\n", BACKUP_CONF_PATH);
        if (file_exists(SYSCTL_CONF_PATH)) {
            if (unlink(SYSCTL_CONF_PATH) == 0) {
                printf("Removed stale %s.\n", SYSCTL_CONF_PATH);
            }
        } else {
            printf("Nothing to restore.\n");
        }
        return 0;
    }

    fp = fopen(BACKUP_CONF_PATH, "r");
    if (!fp) {
        perror("fopen " BACKUP_CONF_PATH);
        return 1;
    }

    while (fgets(line, sizeof(line), fp)) {
        char *eq;
        char *key;
        char *val;

        trim_newline(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        key = line;
        val = eq + 1;

        if (strncmp(key, "sysctl.", 7) == 0) {
            const char *skey = key + 7;
            const SysctlRule *rule = find_sysctl_rule(skey);
            if (!rule) {
                continue;
            }
            if (write_sysctl_value(rule->proc_path, val) == 0) {
                printf("  [RESTORE] %s = %s\n", rule->key, val);
                restored_sysctl++;
            } else {
                fprintf(stderr, "  [WARN]    Failed to restore %s = %s: %s\n",
                        rule->key, val, strerror(errno));
                warnings++;
            }
        } else if (strncmp(key, "service.", 8) == 0) {
            char *rest = key + 8;
            char *dot = strrchr(rest, '.');
            SavedService *entry;
            if (!dot) {
                continue;
            }
            *dot = '\0';
            entry = find_or_add_saved_service(saved, &saved_count, sizeof(saved) / sizeof(saved[0]), rest);
            if (!entry) {
                continue;
            }
            if (strcmp(dot + 1, "enabled") == 0) {
                copy_str(entry->enabled_state, sizeof(entry->enabled_state), val);
            } else if (strcmp(dot + 1, "active") == 0) {
                copy_str(entry->active_state, sizeof(entry->active_state), val);
            }
        }
    }
    fclose(fp);

    /* Restore saved system service states. */
    if (has_systemctl() && is_systemd_booted()) {
        for (i = 0; i < saved_count; i++) {
            const SavedService *s = &saved[i];
            int did_change = 0;

            if (strcmp(s->enabled_state, "enabled") == 0) {
                char *argv_en[] = { "systemctl", "enable", (char *)s->unit, NULL };
                if (run_cmd_capture(argv_en, NULL, 0) == 0) {
                    did_change = 1;
                } else {
                    fprintf(stderr, "  [WARN]    Failed to re-enable %s\n", s->unit);
                    warnings++;
                }
            } else if (strcmp(s->enabled_state, "disabled") == 0) {
                char *argv_dis[] = { "systemctl", "disable", (char *)s->unit, NULL };
                if (run_cmd_capture(argv_dis, NULL, 0) == 0) {
                    did_change = 1;
                }
            }

            if (strcmp(s->active_state, "active") == 0) {
                char *argv_start[] = { "systemctl", "start", (char *)s->unit, NULL };
                if (run_cmd_capture(argv_start, NULL, 0) == 0) {
                    did_change = 1;
                } else {
                    fprintf(stderr, "  [WARN]    Failed to restart %s\n", s->unit);
                    warnings++;
                }
            } else if (strcmp(s->active_state, "inactive") == 0) {
                char *argv_stop[] = { "systemctl", "stop", (char *)s->unit, NULL };
                run_cmd_capture(argv_stop, NULL, 0);
            }

            if (did_change) {
                printf("  [RESTORE] %s (enabled=%s, active=%s)\n",
                       s->unit,
                       s->enabled_state[0] ? s->enabled_state : "unchanged",
                       s->active_state[0] ? s->active_state : "unchanged");
                restored_services++;
            }
        }
    }

    if (unlink(SYSCTL_CONF_PATH) == 0) {
        printf("  [REMOVE]  %s\n", SYSCTL_CONF_PATH);
    } else if (errno != ENOENT) {
        perror("unlink " SYSCTL_CONF_PATH);
        warnings++;
    }

    if (unlink(BACKUP_CONF_PATH) == 0) {
        printf("  [REMOVE]  %s\n", BACKUP_CONF_PATH);
    } else if (errno != ENOENT) {
        perror("unlink " BACKUP_CONF_PATH);
        warnings++;
    }
    rmdir(BACKUP_DIR); /* Ignore error if non-empty. */

    printf("\nRestored %d sysctl value(s) and %d service(s)", restored_sysctl, restored_services);
    if (warnings > 0) {
        printf(" with %d warning(s)", warnings);
    }
    printf(".\n");
    return (warnings > 0) ? 1 : 0;
}

static int cmd_drop_cache(void) {
    MemInfo before, after;
    char before_s[32], after_s[32], delta_s[32];

    if (ensure_root("--drop-cache") != 0) {
        return 1;
    }
    if (parse_meminfo(&before) != 0) {
        perror("Failed to read " PROC_MEMINFO);
        return 1;
    }

    printf("Syncing dirty buffers to disk...\n");
    sync();

    printf("Writing 3 to %s (pagecache + dentries + inodes)...\n", PROC_DROP_CACHES);
    if (write_text_file(PROC_DROP_CACHES, "3\n") != 0) {
        perror("Failed to write " PROC_DROP_CACHES);
        return 1;
    }

    if (parse_meminfo(&after) == 0) {
        format_kb(before.mem_avail_kb, before_s, sizeof(before_s));
        format_kb(after.mem_avail_kb, after_s, sizeof(after_s));
        printf("Available RAM before: %s\n", before_s);
        printf("Available RAM after : %s\n", after_s);
        if (after.mem_avail_kb >= before.mem_avail_kb) {
            format_kb(after.mem_avail_kb - before.mem_avail_kb, delta_s, sizeof(delta_s));
            printf("Estimated reclaimed : %s\n", delta_s);
        }
    }
    printf("Note: Cache dropping is manual-only. Linux will rebuild needed caches automatically.\n");
    return 0;
}

static void print_usage(const char *prog) {
    printf("ramopt %s - Cross-Distro Linux RAM & Sysctl Optimizer\n", RAMOPT_VERSION);
    printf("Usage: %s [OPTION]\n\n", prog ? prog : "ramopt");
    printf("Options:\n");
    printf("  --status       Show RAM, swap/zram, arch, tier, and service status (default)\n");
    printf("  --dry-run      Preview recommended sysctl and service changes safely\n");
    printf("  --apply        Back up originals and apply tier-tuned profile (requires root)\n");
    printf("  --restore      Restore original sysctl/service states and clean up (requires root)\n");
    printf("  --drop-cache   Run sync() and write 3 to drop_caches manually (requires root)\n");
    printf("  --version, -v  Show version information\n");
    printf("  --help, -h     Show this help text\n");
}

int main(int argc, char **argv) {
    if (argc <= 1 || strcmp(argv[1], "--status") == 0) {
        return cmd_status();
    }
    if (strcmp(argv[1], "--dry-run") == 0) {
        return cmd_dry_run();
    }
    if (strcmp(argv[1], "--apply") == 0) {
        return cmd_apply();
    }
    if (strcmp(argv[1], "--restore") == 0) {
        return cmd_restore();
    }
    if (strcmp(argv[1], "--drop-cache") == 0) {
        return cmd_drop_cache();
    }
    if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
        printf("ramopt %s\n", RAMOPT_VERSION);
        return 0;
    }
    if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        print_usage(argv[0]);
        return 0;
    }

    fprintf(stderr, "Unknown option: %s\n\n", argv[1]);
    print_usage(argv[0]);
    return 2;
}
