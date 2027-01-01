// Runs the real guard against real child processes that freeze, crash and run away.
#include "../src/guard.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
static int fails;
#define OK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int mover(const char *how) {
    alarm(30);                                               // never outlive a broken test
    if (!strcmp(how, "crash")) kill(getpid(), SIGKILL);
    if (!strcmp(how, "notes")) for (;;) {
        const char *s = "i[g 1 -2 3 4]i[this one is far too long to be a note and is dropped whole]r[g -5 6 7 8]"; ssize_t r = write(1, s, strlen(s)); (void)r; usleep(100000); }
    if (!strcmp(how, "mute")) for (;;) pause();
    for (int i = 0;; i++) {
        if (!strcmp(how, "freeze") && i == 5) for (;;) pause();
        if (!strcmp(how, "spin") && i == 5) for (;;) {}
        if (!strcmp(how, "stubborn") && i == 0) { signal(SIGTERM, SIG_IGN); signal(SIGINT, SIG_IGN); }
        ssize_t r = write(1, !strcmp(how, "runaway") ? "r" : "i", 1); (void)r;
        usleep(100000);
    }
}
static double until(guard *g, guard_event want, double limit) {
    double t = guard_now(); guard_event e;
    while ((e = guard_poll(g)) == GUARD_OK && guard_now() - t < limit) usleep(50000);
    OK(e == want);
    return guard_now() - t;
}
static bool gone(pid_t p) { return kill(p, 0) != 0 && errno == ESRCH; }

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "orphan")) { guard_follow_parent(); return mover("spin"); }
    if (argc > 1) return mover(argv[1]);
    setvbuf(stdout, NULL, _IOLBF, 0);
    guard g; guard_init(&g); pid_t p; double s;
    struct { const char *how; guard_event e; double max; } T[] = {
        {"crash", GUARD_EXITED, 3}, {"freeze", GUARD_FROZEN, 2.5}, {"spin", GUARD_FROZEN, 2.5},
        {"mute", GUARD_FROZEN, 4}, {"runaway", GUARD_RUNAWAY, 7}};
    for (int i = 0; i < 5; i++) {
        OK(guard_start(&g, argv[0], T[i].how)); p = g.pid;
        s = until(&g, T[i].e, 9); OK(s < T[i].max); OK(gone(p)); OK(guard_poll(&g) == GUARD_IDLE);
        printf("%-8s released after %.1f s\n", T[i].how, s);
    }
    char note[48] = "";                                       // text between the heartbeats
    OK(guard_start(&g, argv[0], "notes")); OK(!guard_note(&g, note)); usleep(350000); OK(guard_poll(&g) == GUARD_OK);
    OK(g.state == 'r' && g.roll_since > 0); OK(guard_note(&g, note) && !strcmp(note, "g 1 -2 3 4")); int more = 0; while (guard_note(&g, note)) { more++; OK(!strncmp(note, "g ", 2)); } OK(more % 2 == 1 && !strcmp(note, "g -5 6 7 8")); guard_kill(&g);

    const char *any[] = {"good", "spin", "stubborn"};        // the shortcut path
    for (int i = 0; i < 3; i++) {
        OK(guard_start(&g, argv[0], any[i])); p = g.pid; usleep(i == 1 ? 700000 : 300000);
        double t = guard_now(); guard_kill(&g); s = guard_now() - t;
        OK(gone(p)); OK(s < .1);
        printf("shortcut on a %s mover: gone in %.0f ms\n", any[i], s * 1000);
    }
    OK(guard_start(&g, argv[0], "good")); OK(until(&g, GUARD_OK, 3) >= 3);    // a healthy one is left alone
    for (int i = 0; i < 200000; i++) guard_send(&g, ".\n");                    // full pipe cannot block us
    guard_kill(&g); guard_kill(&g); guard_send(&g, ".\n");
    for (int i = 0; i < 200; i++) { OK(guard_start(&g, argv[0], "good")); guard_kill(&g); }
    OK(!guard_start(&g, "/nonexistent", "x")); OK(guard_poll(&g) != GUARD_OK);

    int pp[2]; if (pipe(pp)) return 1;                       // guard itself dies: mover must follow
    pid_t mid = fork();
    if (!mid) { guard h; guard_init(&h); guard_start(&h, argv[0], "orphan"); ssize_t r = write(pp[1], &h.pid, sizeof h.pid); (void)r; usleep(500000); _exit(0); }
    ssize_t r = read(pp[0], &p, sizeof p); (void)r; waitpid(mid, NULL, 0);
    for (int i = 0; i < 40 && !gone(p); i++) usleep(50000);
    int zombie = 0; char path[64], st[256] = ""; snprintf(path, sizeof path, "/proc/%d/stat", p);   // containers may not reap
    FILE *f = fopen(path, "r"); if (f) { if (fgets(st, sizeof st, f)) zombie = strstr(st, ") Z") != NULL; fclose(f); }
    OK(gone(p) || zombie); if (!gone(p)) kill(p, SIGKILL);
    puts("guard crash: mover left by itself");
    puts(fails ? "GUARD TESTS FAILED" : "guard tests passed");
    return fails != 0;
}
