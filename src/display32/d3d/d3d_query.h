/*
 * Direct3D 9's queries: which ones a context has made, which wait for the
 * engine, and the records that answer them. The runtime creates, issues and
 * deletes a query by commands in a DP2 call and reads answers back from the
 * same buffer after one: D3DHAL_DP2RESPONSE records of D3DDP2OP_RESPONSEQUERY
 * from dwCommandOffset to dwErrorOffset (um\d3dhal.h 1609-1622; where they go
 * is docs\specifications\ddi9-on-win9x.md, question 7). An answer may come in
 * any later call, so nothing here waits.
 *
 * Pure: the engine is asked through a function. Host tested in
 * tests\host\test_d3d_query.c.
 */
#ifndef VELOCITY9X_D3D_QUERY_H
#define VELOCITY9X_D3D_QUERY_H

#include "velocity9x/types.h"

/* D3DQUERYTYPE (d3d9types.h 305-320). */
#define V9X_D3D_QUERY_EVENT     8ul
#define V9X_D3D_QUERY_OCCLUSION 9ul
/* D3DISSUE_. */
#define V9X_D3D_QUERY_END       1ul
#define V9X_D3D_QUERY_BEGIN     2ul

/* At once, over every context. A slot is also the place the engine writes
 * that query's counts to. */
#define V9X_D3D_QUERIES         1024u
#define V9X_D3D_QUERY_NONE      0xfffffffful

typedef struct v9x_d3d_query {
    const void *owner;      /* the context; 0: a free slot */
    v9x_u32 id;
    v9x_u32 type;
    v9x_u32 begun;
    v9x_u32 waiting;        /* ended, and not answered */
    v9x_u32 number;         /* what the engine gave at the end; 0: nothing */
    v9x_u32 order;          /* of the ends, the oldest answered first */
} V9X_D3D_QUERY;

/* All zero to begin with. */
typedef struct v9x_d3d_query_table {
    V9X_D3D_QUERY query[V9X_D3D_QUERIES];
    v9x_u32 begun;          /* how many are between begin and end */
    v9x_u32 waiting;
    v9x_u32 order;
} V9X_D3D_QUERY_TABLE;

/* A query made; one of the same owner and id is replaced. Its slot, or NONE
 * when there is no room. */
v9x_u32 v9x_d3d_query_create(V9X_D3D_QUERY_TABLE *table, const void *owner,
                             v9x_u32 id, v9x_u32 type);
v9x_u32 v9x_d3d_query_find(const V9X_D3D_QUERY_TABLE *table,
                           const void *owner, v9x_u32 id);
void v9x_d3d_query_delete(V9X_D3D_QUERY_TABLE *table, const void *owner,
                          v9x_u32 id);
/* Every query of a context that is going. */
void v9x_d3d_query_forget(V9X_D3D_QUERY_TABLE *table, const void *owner);

/* Begun; and ended, with the engine's number for it. One ended again before
 * it was answered is answered once, with the later count. */
void v9x_d3d_query_begin(V9X_D3D_QUERY_TABLE *table, v9x_u32 slot);
void v9x_d3d_query_end(V9X_D3D_QUERY_TABLE *table, v9x_u32 slot,
                       v9x_u32 number);

/* 1 with the pixels counted once the engine has done number, else 0. */
typedef int (*v9x_d3d_query_read_fn)(v9x_u32 slot, v9x_u32 number,
                                     v9x_u32 *pixels);

/* The answers owner can have now, into at most room bytes at out. The bytes
 * written: 0 for none. An event is answered TRUE, an occlusion query with
 * its count, and one the engine gave no number with 0. */
#define V9X_D3D_QUERY_RECORD_BYTES 20ul
v9x_u32 v9x_d3d_query_respond(V9X_D3D_QUERY_TABLE *table, const void *owner,
                              v9x_d3d_query_read_fn read, v9x_u8 *out,
                              v9x_u32 room);

#endif
