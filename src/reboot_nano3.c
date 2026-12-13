/*
 * reboot_nano3.c
 *
 * A Linux daemon that checks system uptime every -i minutes,
 * and reboots if uptime exceeds -d days.
 *
 * Usage: reboot_nano3 [-i interval_minutes] [-d max_days] [-l file] [-D] [-v] [-h]
 *
 *   -i <minutes>   Polling interval in minutes (default: 60)
 *   -d <days>      Uptime threshold in days (default: 21)
 *   -l <file>      Append a line to <file> before each reboot (absolute path,
 *                  put it on flash so it survives the reboot)
 *   -D             Run in foreground with debug output
 *   -v             Show version and exit
 *   -h             Show help and exit
 *
 * Messages go to syslog (facility LOG_DAEMON); with -D they are also
 * printed on stderr.
 */

#include <stdio.h>        /* fprintf, fopen, fscanf, FILE* */
#include <stdlib.h>       /* exit, strtol, EXIT_… */
#include <string.h>       /* strerror */
#include <time.h>         /* time, localtime_r, strftime */
#include <unistd.h>       /* fork, setsid, chdir, close, dup2, execl, write, fsync, sysconf, getopt, geteuid, sleep, sync */
#include <fcntl.h>        /* open, O_* flags */
#include <sys/types.h>    /* pid_t */
#include <sys/stat.h>     /* umask, fstat, S_ISREG */
#include <signal.h>       /* signal, SIGCHLD, SIGHUP */
#include <sys/reboot.h>   /* reboot(2), RB_AUTOBOOT */
#include <syslog.h>       /* openlog, syslog, setlogmask */
#include <errno.h>        /* errno */
#include <limits.h>       /* INT_MIN, INT_MAX (integer bounds) */

#define VERSION "0.4"
#define DEFAULT_INTERVAL  60
#define DEFAULT_MAX_DAYS  21
#define REBOOT_CMD        "/sbin/reboot"
#define REBOOT_GRACE_SECONDS 120   /* time init gets for a clean reboot before we force one */

static int interval_minutes = DEFAULT_INTERVAL;
static int max_days = DEFAULT_MAX_DAYS;
static int debug_mode = 0;
static const char *reboot_log_path = NULL;   /* -l: persistent record of reboots */

static void print_usage(const char *prog) {
    fprintf(stderr,
        "%s v%s\n\n"
        "Usage: %s [-i interval_minutes] [-d max_days] [-l file] [-D] [-v] [-h]\n\n"
        "  -i <minutes>   Polling interval in minutes (default: %d)\n"
        "  -d <days>      Uptime threshold in days (default: %d)\n"
        "  -l <file>      Append a line to <file> before each reboot (absolute path)\n"
        "  -D             Run in foreground with debug output\n"
        "  -v             Show version and exit\n"
        "  -h             Show this help and exit\n",
        prog, VERSION, prog, DEFAULT_INTERVAL, DEFAULT_MAX_DAYS);
}

static void daemonize(void) {
    pid_t pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);
    if (setsid() < 0) exit(EXIT_FAILURE);
    (void)signal(SIGCHLD, SIG_IGN);
    (void)signal(SIGHUP, SIG_IGN);
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);
    umask(022);
    (void)chdir("/");
    for (int fd = sysconf(_SC_OPEN_MAX); fd >= 0; fd--) close(fd);

    /* Point stdin/stdout/stderr at /dev/null so files opened later never get fds 0-2. */
    int null_fd = open("/dev/null", O_RDWR);
    if (null_fd >= 0) {
        (void)dup2(null_fd, STDIN_FILENO);
        (void)dup2(null_fd, STDOUT_FILENO);
        (void)dup2(null_fd, STDERR_FILENO);
        if (null_fd > STDERR_FILENO) close(null_fd);
    }
}

static int safe_strtol(const char *nptr) {
    char *endptr;
    errno = 0;
    long val = strtol(nptr, &endptr, 10);

    if (errno == ERANGE || val < INT_MIN || val > INT_MAX) {
        fprintf(stderr, "Error: numeric overflow/underflow parsing '%s'\n", nptr);
        exit(EXIT_FAILURE);
    }
    if (endptr == nptr || *endptr != '\0') {
        fprintf(stderr, "Error: invalid integer input '%s'\n", nptr);
        exit(EXIT_FAILURE);
    }
    return (int)val;
}

static long read_uptime_seconds(void) {
    FILE *f = fopen("/proc/uptime", "r");
    if (!f) {
        syslog(LOG_WARNING, "cannot open /proc/uptime: %m");
        return -1;
    }
    double up = 0;
    if (fscanf(f, "%lf", &up) != 1) {
        syslog(LOG_WARNING, "cannot parse /proc/uptime");
        fclose(f);
        return -1;
    }
    fclose(f);
    return (long)up;
}

/*
 * Open the -l file for appending. We run as root and the file may live in a
 * directory other users can write to, so refuse symlinks and anything that is
 * not a regular file (O_NONBLOCK keeps a FIFO from blocking us).
 */
static int open_reboot_log(void) {
    int fd = open(reboot_log_path,
                  O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

/* Append one line to the -l file and fsync it, so the reason survives the reboot. */
static void record_reboot(const char *what, double up_days) {
    if (!reboot_log_path) return;

    int fd = open_reboot_log();
    if (fd < 0) {
        syslog(LOG_WARNING, "cannot open %s: %m", reboot_log_path);
        return;
    }

    char stamp[32];
    time_t now = time(NULL);
    struct tm tm;
    if (!localtime_r(&now, &tm) || strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm) == 0)
        snprintf(stamp, sizeof stamp, "%lld", (long long)now);

    char line[192];
    int len = snprintf(line, sizeof line, "%s reboot_nano3 v%s: uptime %.2f days > %d, %s\n",
                       stamp, VERSION, up_days, max_days, what);
    if (len < 0 || (size_t)len >= sizeof line
            || write(fd, line, (size_t)len) != len || fsync(fd) < 0)
        syslog(LOG_WARNING, "cannot write reboot record to %s: %m", reboot_log_path);
    close(fd);
}

/*
 * Ask init for a clean reboot so services stop and filesystems unmount.
 * Init sends SIGTERM to every process during shutdown, so normally we die
 * while sleeping here. If we are still alive after the grace period, force it.
 */
static void do_reboot(double up_days) {
    syslog(LOG_NOTICE, "uptime exceeded %d days, requesting reboot via %s", max_days, REBOOT_CMD);
    record_reboot("requesting clean reboot", up_days);
    sync();

    pid_t pid = fork();
    if (pid == 0) {
        execl(REBOOT_CMD, "reboot", (char *)NULL);
        syslog(LOG_ERR, "exec %s: %m", REBOOT_CMD);
        _exit(127);
    }
    if (pid < 0) {
        syslog(LOG_ERR, "fork: %m");
    } else {
        sleep(REBOOT_GRACE_SECONDS);
    }

    syslog(LOG_CRIT, "clean reboot did not happen, forcing reboot");
    record_reboot("clean reboot did not happen, forcing reboot", up_days);
    sync();
    reboot(RB_AUTOBOOT);
    syslog(LOG_ERR, "reboot: %m");
}

int main(int argc, char *argv[]) {
    int opt;
    while ((opt = getopt(argc, argv, "i:d:l:Dvh")) != -1) {
        switch (opt) {
            case 'i': interval_minutes = safe_strtol(optarg); break;
            case 'd': max_days = safe_strtol(optarg); break;
            case 'l': reboot_log_path = optarg; break;
            case 'D': debug_mode = 1; break;
            case 'v': fprintf(stderr, "%s v%s\n", argv[0], VERSION); return EXIT_SUCCESS;
            case 'h': print_usage(argv[0]); return EXIT_SUCCESS;
            default: print_usage(argv[0]); return EXIT_FAILURE;
        }
    }

    /* Upper bound keeps interval_minutes * 60 within int range. */
    if (interval_minutes < 1 || interval_minutes > INT_MAX / 60) {
        fprintf(stderr, "Error: -i must be between 1 and %d minutes\n", INT_MAX / 60);
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }
    /* A threshold below 1 day would reboot the device on every boot. */
    if (max_days < 1) {
        fprintf(stderr, "Error: -d must be at least 1 day\n");
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }
    /* daemonize() changes to /, so a relative path would silently point somewhere else. */
    if (reboot_log_path && reboot_log_path[0] != '/') {
        fprintf(stderr, "Error: -l needs an absolute path\n");
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    if (geteuid() != 0) {
        fprintf(stderr, "Error: This daemon must be run as root.\n");
        return EXIT_FAILURE;
    }

    /* Check the -l file early, but keep running: the reboot matters more than the record. */
    if (reboot_log_path) {
        int fd = open_reboot_log();
        if (fd < 0)
            fprintf(stderr, "Warning: cannot open %s (%s); reboots will not be recorded there\n",
                    reboot_log_path, strerror(errno));
        else
            close(fd);
    }

    fprintf(stderr, "Starting daemon:\nCheck interval = %d min, max uptime = %d days\n", interval_minutes, max_days);

    if (!debug_mode) {
        if (argc == 1) {
            fprintf(stderr, "Run `%s -h` for help.\n", argv[0]);
        }
        daemonize();
    }

    /* Open syslog after daemonize(): its close-all-fds loop would close the log socket. */
    openlog("reboot_nano3", LOG_PID | (debug_mode ? LOG_PERROR : 0), LOG_DAEMON);
    if (!debug_mode) setlogmask(LOG_UPTO(LOG_INFO));
    syslog(LOG_INFO, "v%s started: check interval %d min, max uptime %d days, reboot log %s",
           VERSION, interval_minutes, max_days, reboot_log_path ? reboot_log_path : "none");

    while (1) {
        long up_sec = read_uptime_seconds();
        if (up_sec >= 0) {
            double up_days = up_sec / 86400.0;
            syslog(LOG_DEBUG, "current uptime: %.2f days", up_days);
            if (up_days > max_days) do_reboot(up_days);
        }
        sleep((unsigned)interval_minutes * 60);
    }

    return EXIT_SUCCESS;
}
