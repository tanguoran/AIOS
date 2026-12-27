// Compiled only into the disposable QMP test compositor. The PID is the
// GTK Wayland connection in its own PID namespace. Never accept a PID from
// either the channel or an application. pidfd pins this exact process.
#include <sys/syscall.h>

static struct wl_event_source *test_timer;
static int test_client_fd = -1;

static int test_resume_gtk(void *unused) {
    (void)unused;
    if (syscall(SYS_pidfd_send_signal, test_client_fd, SIGCONT, NULL, 0)) fail(61);
    close(test_client_fd);
    test_client_fd = -1;
    wl_event_source_remove(test_timer);
    fprintf(stderr, "TEST GTK continued\n");
    return 0;
}

static void test_pause_gtk(struct view *v) {
    if (server.slot != GUI_GTK || test_timer || !top(v)) return;
    pid_t pid;
    uid_t uid;
    gid_t gid;
    wl_client_get_credentials(wl_resource_get_client(v->surface->resource), &pid, &uid, &gid);
    if (pid <= 1 || uid != gui_apps[GUI_GTK].uid || pid == getpid()) fail(62);
    test_client_fd = syscall(SYS_pidfd_open, pid, 0);
    test_timer = wl_event_loop_add_timer(server.loop, test_resume_gtk, NULL);
    if (test_client_fd < 0 || !test_timer || wl_event_source_timer_update(test_timer, 16000) < 0 ||
        syscall(SYS_pidfd_send_signal, test_client_fd, SIGSTOP, NULL, 0)) fail(63);
    char path[64], line[128];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    for (int i=0; i<50; ++i) {
        FILE *file = fopen(path, "re");
        if (!file) break;
        int stopped = 0;
        while (fgets(line, sizeof(line), file))
            if (!strncmp(line, "State:\tT", 8)) { stopped = 1; break; }
        fclose(file);
        if (stopped) {
            fprintf(stderr, "TEST GTK stopped\n");
            return;
        }
        usleep(2000);
    }
    fail(64);
}
