#include "guard.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

double guard_now(void) {
    struct timespec ts;
#ifdef __APPLE__
    clock_gettime(CLOCK_UPTIME_RAW, &ts);
#else
    clock_gettime(CLOCK_MONOTONIC, &ts);
#endif
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

void guard_init(guard *g) {
    memset(g, 0, sizeof *g);
    g->to = g->from = -1;
    signal(SIGPIPE, SIG_IGN);
}

static void reap(guard *g) {
    if (g->dying && waitpid(g->dying, NULL, WNOHANG) != 0) g->dying = 0;
}

static void close_pipes(guard *g) {
    if (g->to >= 0) close(g->to);
    if (g->from >= 0) close(g->from);
    g->to = g->from = -1;
}

void guard_kill(guard *g) {
    if (g->pid > 0) {
        // Our own child, not yet reaped, so this pid cannot belong to anyone else.
        kill(g->pid, SIGKILL);
        g->dying = g->pid;
        g->pid = 0;
        for (int i = 0; i < 100 && g->dying; i++) { reap(g); if (g->dying) usleep(1000); }
    }
    close_pipes(g);
    g->state = 0;
}

bool guard_start(guard *g, const char *path, const char *arg) {
    guard_kill(g);
    reap(g);
    if (g->dying) return false;              // never two movers at once
    int in[2], out[2];
    if (pipe(in)) return false;
    if (pipe(out)) { close(in[0]); close(in[1]); return false; }
    int fds[4] = {in[0], in[1], out[0], out[1]};
    for (int i = 0; i < 4; i++) fcntl(fds[i], F_SETFD, FD_CLOEXEC);
    fcntl(in[1], F_SETFL, O_NONBLOCK);       // neither side can ever block the other
    fcntl(out[0], F_SETFL, O_NONBLOCK);
    fcntl(out[1], F_SETFL, O_NONBLOCK);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    char *argv[] = {(char *)path, (char *)arg, NULL};
    pid_t pid = 0;
    int err = posix_spawn(&pid, path, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(in[0]);
    close(out[1]);
    g->to = in[1];
    g->from = out[0];
    if (err) { close_pipes(g); return false; }
    g->pid = pid;
    g->started = g->beat = guard_now();
    g->roll_since = 0;
    g->heard = g->in_note = false;
    g->noted = g->read = 0;
    g->state = 0;
    return true;
}

bool guard_send(guard *g, const char *line) {
    size_t n = strlen(line);                 // short lines go through a pipe whole or not at all
    return g->to >= 0 && write(g->to, line, n) == (ssize_t)n;
}

// True when c belongs to a note and is not a heartbeat.
static bool take_note(guard *g, char c) {
    if (c == '[') { g->in_note = true; g->note_n = 0; return true; }
    if (!g->in_note) return false;
    if (c == ']') {
        g->in_note = false;
        if (g->note_n < sizeof g->note) {        // longer ones are dropped whole
            char *to = g->notes[g->noted++ % GUARD_NOTES];
            memcpy(to, g->note, g->note_n);
            to[g->note_n] = 0;
        }
    } else if (g->note_n < sizeof g->note - 1) g->note[g->note_n++] = c;
    else g->note_n = sizeof g->note;
    return true;
}

bool guard_note(guard *g, char out[48]) {
    if (g->noted - g->read > GUARD_NOTES) g->read = g->noted - GUARD_NOTES;
    if (g->read == g->noted) return false;
    memcpy(out, g->notes[g->read++ % GUARD_NOTES], sizeof g->note);
    return true;
}

guard_event guard_poll(guard *g) {
    reap(g);
    if (g->pid <= 0) return GUARD_IDLE;
    if (waitpid(g->pid, NULL, WNOHANG) != 0) {
        g->pid = 0;
        close_pipes(g);
        g->state = 0;
        return GUARD_EXITED;
    }
    char buf[4096];
    ssize_t n = read(g->from, buf, sizeof buf);
    double now = guard_now();
    for (ssize_t i = 0; i < n; i++) {
        g->heard = true;
        g->beat = now;
        if (take_note(g, buf[i])) continue;
        g->state = buf[i];
        if (buf[i] != 'r' && buf[i] != 'g') g->roll_since = 0;
        else if (!g->roll_since) g->roll_since = now;
    }
    if (now - g->beat > (g->heard ? GUARD_SILENCE : GUARD_STARTUP)) { guard_kill(g); return GUARD_FROZEN; }
    if (g->roll_since && now - g->roll_since > (g->state == 'g' ? GUARD_DRIFT : GUARD_ROLL)) { guard_kill(g); return GUARD_RUNAWAY; }
    return GUARD_OK;
}

static pid_t parent;
static void *follow(void *unused) {
    (void)unused;
    for (;;) { if (getppid() != parent) _exit(0); usleep(200000); }
}
void guard_follow_parent(void) {
    parent = getppid();
    pthread_t t;
    if (parent == 1 || pthread_create(&t, NULL, follow, NULL)) _exit(1);
    pthread_detach(t);
}
