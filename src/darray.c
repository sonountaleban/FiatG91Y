#include <stdlib.h>
#include <string.h>
#include "darray.h"

void da_init(DArray *a, int esize, int max)
{
    a->data = NULL;
    a->n = 0;
    a->cap = 0;
    a->esize = esize;
    a->max = max;
}

void da_free(DArray *a)
{
    free(a->data);
    da_init(a, a->esize, a->max);
}

void *da_push(DArray *a)
{
    unsigned char *p;
    int ncap;

    if (a->max > 0 && a->n >= a->max)
        return NULL;
    if (a->n >= a->cap) {
        ncap = a->cap ? a->cap * 2 : 32;
        if (a->max > 0 && ncap > a->max)
            ncap = a->max;
        p = (unsigned char *)realloc(a->data, (size_t)ncap * (size_t)a->esize);
        if (!p)
            return NULL;
        a->data = p;
        a->cap = ncap;
    }
    p = a->data + (size_t)a->n * (size_t)a->esize;
    memset(p, 0, (size_t)a->esize);
    a->n++;
    return p;
}

void da_remove_swap(DArray *a, int i)
{
    if (i < 0 || i >= a->n)
        return;
    if (i != a->n - 1)
        memcpy(a->data + (size_t)i * (size_t)a->esize,
               a->data + (size_t)(a->n - 1) * (size_t)a->esize, (size_t)a->esize);
    a->n--;
}

void da_remove_keep(DArray *a, int i)
{
    if (i < 0 || i >= a->n)
        return;
    memmove(a->data + (size_t)i * (size_t)a->esize, a->data + (size_t)(i + 1) * (size_t)a->esize,
            (size_t)(a->n - i - 1) * (size_t)a->esize);
    a->n--;
}

void da_clear(DArray *a)
{
    a->n = 0;
}
