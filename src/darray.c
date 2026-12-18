/* darray.c - a small growable array of fixed-size elements (C89).
 *
 * Why it exists: the object list and the particle list both need "a pile of identical structs
 * that grows and shrinks while the game runs". Writing the growth and removal logic once keeps
 * those two modules short and means there is one place to look for memory bugs.
 *
 * Design choices:
 *  - Elements are stored BY VALUE in one block of memory (not as a list of pointers), so walking
 *    the array is cache friendly, which matters with thousands of particles on a slow machine.
 *  - The price: the block may move when it grows, so a pointer to an element is only valid until
 *    the next da_push(). Callers keep indices or ids instead (see objects.h and particles.h).
 *  - The optional 'max' makes the array refuse to grow. The particle system uses it as a hard
 *    memory/speed cap (da_push() then returns NULL and the caller decides what to do).
 *  - Growth doubles the capacity (amortised O(1) per push). Memory is never shrunk: the game
 *    reuses it all the time, so releasing it would only cause realloc churn. */
#include <stdlib.h>
#include <string.h>
#include "darray.h"

/* Starts an empty array. No memory is allocated until the first push. */
void da_init(DArray *a, int esize, int max)
{
    a->data = NULL;
    a->n = 0;
    a->cap = 0;
    a->esize = esize;
    a->max = max;
}

/* Releases the memory and leaves a valid empty array (esize and max are kept, so it can be reused). */
void da_free(DArray *a)
{
    free(a->data);
    da_init(a, a->esize, a->max);
}

/* Appends one element, zero-filled (callers rely on that: a new Particle or Object starts with
 * every field 0 and only sets what it needs). Returns NULL when the array is at its 'max' or the
 * system is out of memory; in both cases the array is left unchanged. */
void *da_push(DArray *a)
{
    unsigned char *p;
    int ncap;

    if (a->max > 0 && a->n >= a->max)
        return NULL;
    if (a->n >= a->cap) {
        /* full: double the block (32 elements to start with), but never beyond 'max' */
        ncap = a->cap ? a->cap * 2 : 32;
        if (a->max > 0 && ncap > a->max)
            ncap = a->max;
        p = (unsigned char *)realloc(a->data, (size_t)ncap * (size_t)a->esize);
        if (!p)
            return NULL;                    /* realloc failed: the old block is still valid */
        a->data = p;
        a->cap = ncap;
    }
    p = a->data + (size_t)a->n * (size_t)a->esize;
    memset(p, 0, (size_t)a->esize);
    a->n++;
    return p;
}

/* Fast removal: the LAST element is copied into the hole, so the order changes but the cost is
 * constant. This is what the particle system uses (hundreds die every second and their order
 * does not matter). Out-of-range indices are ignored. */
void da_remove_swap(DArray *a, int i)
{
    if (i < 0 || i >= a->n)
        return;
    if (i != a->n - 1)
        memcpy(a->data + (size_t)i * (size_t)a->esize,
               a->data + (size_t)(a->n - 1) * (size_t)a->esize, (size_t)a->esize);
    a->n--;
}

/* Order-preserving removal: everything after element i moves down one place (O(n)).
 * For lists where the order matters; memmove, not memcpy, because the ranges overlap. */
void da_remove_keep(DArray *a, int i)
{
    if (i < 0 || i >= a->n)
        return;
    memmove(a->data + (size_t)i * (size_t)a->esize, a->data + (size_t)(i + 1) * (size_t)a->esize,
            (size_t)(a->n - i - 1) * (size_t)a->esize);
    a->n--;
}

/* Empties the array but keeps its memory for the next round (used when a flight is restarted). */
void da_clear(DArray *a)
{
    a->n = 0;
}
