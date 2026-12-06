/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#ifndef KIRIMASIM_EMBED_ENTRY_ABI_H
#define KIRIMASIM_EMBED_ENTRY_ABI_H

/* The internal entries that the generated C entries of a library call
 * (LIB_EXPORT_SPEC.md 5). The library's export list hides them; only the
 * generated km_<name>_* entries are visible. lib-create writes this text
 * into the generated source, so the two cannot differ.
 *
 * A port is described by its hierarchical name in the saved design, its
 * width in bits, and its flags. Inputs and outputs are passed as arrays of
 * pointers in the order of the ports, inputs first: a scalar input points
 * at its svLogic or svBit, a vector input is the svLogicVecVal or
 * svBitVecVal pointer that DPI-C passes; an output points where its value
 * is written.
 *
 * Beside the saved design, a library holds its binding (what a direct run
 * of the design gives its VM: kirimasim/embed/binding.h), and with
 * --tier=native the tables of the generated modules linked into it. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    KIRIMA_EMBED_PORT_OUTPUT = 1,     /* M drives the port */
    KIRIMA_EMBED_PORT_FOUR_STATE = 2, /* svLogic or svLogicVecVal; otherwise svBit or svBitVecVal */
    KIRIMA_EMBED_PORT_SCALAR = 4      /* svLogic or svBit; otherwise a vector */
};

/* The options of a model: */
enum {
    KIRIMA_EMBED_TWO_STATE = 1 /* --state=2 at lib-create */
};

/* The table of a generated module (tier 2) linked into the library, as
 * kirimasim/kernel/model_abi.h declares its query. */
struct kirima_module_table;
typedef const struct kirima_module_table* (*kirima_embed_table_fn)(uint32_t kernel_major,
                                                                   uint32_t kernel_minor);

/* `regular` and `known` are null when the library holds no such module. */
void* kirima_embed_create(const unsigned char* sir, size_t size, const char* binding,
                          size_t binding_size, kirima_embed_table_fn regular,
                          kirima_embed_table_fn known, size_t ports, const char* const* names,
                          const uint32_t* widths, const uint8_t* flags, const char* scope,
                          uint64_t seed, uint32_t options, FILE* out, FILE* err);
int kirima_embed_eval(void* model, int64_t t, const void* const* inputs, void* const* outputs,
                      uint32_t* now, uint32_t* after_nba);
void kirima_embed_finish(void* model);
void kirima_embed_destroy(void* model);

#ifdef __cplusplus
}
#endif

#endif
