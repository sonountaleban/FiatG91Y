/* darray.h - small growable array of fixed-size elements (C89).
 * Used for the object list and the particle list. Elements are stored by value, so a
 * pointer to an element is only valid until the next da_push() (the array may move):
 * keep indices or ids, not pointers. */
#ifndef DARRAY_H
#define DARRAY_H

#include <stddef.h>

typedef struct DArray {
    unsigned char *data;
    int n;                /* elements in use */
    int cap;              /* elements allocated */
    int esize;            /* bytes per element */
    int max;              /* upper limit for n, 0 = unlimited */
} DArray;

void  da_init(DArray *a, int esize, int max);
void  da_free(DArray *a);
/* Appends a zeroed element. Returns NULL when the array is at its limit or memory is out. */
void *da_push(DArray *a);
/* Removes element i by moving the last one into its place (order not kept, O(1)). */
void  da_remove_swap(DArray *a, int i);
/* Removes element i and keeps the order (O(n)). */
void  da_remove_keep(DArray *a, int i);
void  da_clear(DArray *a);

#define DA_AT(a, T, i) ((T *)((a)->data + (size_t)(i) * (size_t)(a)->esize))

#endif
