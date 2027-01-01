#include "learn.h"
#include <math.h>

#define FADE 0.995           // per click anywhere, so old habits wear off

uint64_t learn_hash(const char *s) {                        // FNV-1a
    uint64_t h = 14695981039346656037u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211u;
    return h;
}

static int find(const learned *l, uint64_t key) {
    for (int i = 0; i < l->n; i++) if (l->key[i] == key) return i;
    return -1;
}

static int place(learned *l, uint64_t key) {
    int at = find(l, key);
    if (at >= 0) return at;
    if (l->n < LEARN_MAX) at = l->n++;
    else {
        at = 0;
        for (int i = 1; i < l->n; i++) if (l->score[i] < l->score[at]) at = i;
    }
    l->key[at] = key;
    l->score[at] = 0;
    return at;
}

void learn_click(learned *l, uint64_t key) {
    for (int i = 0; i < l->n; i++) l->score[i] *= FADE;
    l->score[place(l, key)] += 1;
}

double learn_favour(const learned *l, uint64_t key) {
    int at = find(l, key);
    if (at < 0 || l->score[at] < 2.9) return 0;
    return l->score[at] / (l->score[at] + 10);
}

void learn_set(learned *l, uint64_t key, double score) {
    if (isfinite(score) && score > 0) l->score[place(l, key)] = fmin(score, 1 / (1 - FADE));
}
