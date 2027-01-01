// Which buttons are clicked often. Pure logic: no OS calls.
#ifndef LEARN_H
#define LEARN_H
#include <stddef.h>
#include <stdint.h>
#define LEARN_MAX 400
typedef struct { uint64_t key[LEARN_MAX]; double score[LEARN_MAX]; int n; } learned;
uint64_t learn_hash(const char *text);
void learn_click(learned *l, uint64_t key);
double learn_favour(const learned *l, uint64_t key);        // 0-1; 0 until clicked three times
void learn_set(learned *l, uint64_t key, double score);     // when loading; ignores nonsense
#endif
