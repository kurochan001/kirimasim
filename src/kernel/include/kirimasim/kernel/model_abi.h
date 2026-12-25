// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/kernel/abi.h"
#include <signal.h>
#ifdef __cplusplus
extern "C" {
#endif
#define KIRIMA_MODULE_DESCRIPTOR 1u
#define KIRIMA_MODEL_LAYOUT_64_V1 1u
#if defined(_WIN32)
#define KIRIMA_MODULE_EXPORT __declspec(dllexport)
#else
#define KIRIMA_MODULE_EXPORT __attribute__((visibility("default")))
#endif

enum kirima_body_kind { KIRIMA_MODEL_PROCESS, KIRIMA_MODEL_SUBROUTINE };
typedef struct kirima_model_identity {
    uint32_t sir_version, layout_revision;
    uint8_t design_sha256[32];
} kirima_model_identity;
typedef struct kirima_model_field {
    uint64_t offset, logical_offset, bytes, elements;
    uint32_t row, cells_per_element;
} kirima_model_field;
typedef struct kirima_model_layout {
    uint32_t kind, row, field_count, alignment;
    uint64_t bytes, logical_bytes;
    const kirima_model_field* fields;
} kirima_model_layout;
/* Passed as the opaque frame of a module resume. The host owns this
 * record and aligned payload for the run. continuation and private_state
 * start at zero. A model with private resources supplies dispose; the host
 * calls it once after the scheduler releases every use, including on kill. */
typedef struct kirima_model_activation {
    const kirima_kernel_api* kernel;
    uint32_t process, continuation;
    void* payload;
    void* private_state;
} kirima_model_activation;
typedef struct kirima_model_body {
    kirima_model_layout layout;
    kirima_resume_fn resume;
    void (*dispose)(kirima_context*, kirima_model_activation*);
} kirima_model_body;
typedef struct kirima_service_requirement {
    uint32_t id, version;
} kirima_service_requirement;
typedef struct kirima_module_table {
    uint32_t descriptor_version, table_bytes, abi_major, minimum_minor;
    kirima_model_identity identity;
    uint32_t body_count, service_count;
    const kirima_model_body* bodies;
    const kirima_service_requirement* services;
} kirima_module_table;
/* Optional versioned tail of the descriptor. The ordinary descriptor remains
 * the prefix. Its entries do not require the fusion service. */
#define KIRIMA_SERVICE_FUSION 19u
#define KIRIMA_FUSION_VERSION 1u
typedef struct kirima_fusion_api {
    uint32_t table_bytes;
} kirima_fusion_api;
typedef struct kirima_fusion_slot {
    uint32_t slot, width, planes;
} kirima_fusion_slot;
typedef struct kirima_fusion_edge {
    uint64_t bits, members;
} kirima_fusion_edge;
typedef struct kirima_fusion_step {
    uint64_t consumers;
    const kirima_fusion_edge* partial;
    uint32_t partial_count;
} kirima_fusion_step;
typedef struct kirima_fusion_write {
    uint32_t member, slot;
    uint64_t old_a, old_b, new_a, new_b;
} kirima_fusion_write;
typedef struct kirima_fusion_trace {
    kirima_fusion_write* records;
    uint64_t capacity, count;
} kirima_fusion_trace;
/* Borrowed only until evaluate returns. The generated code may access the
 * validated slot words and the dirty set, with no observer reentry. Its
 * visited mask records the completed prefix for wait rearm and accounting. */
typedef struct kirima_fusion_batch {
    const volatile sig_atomic_t* interrupt;
    uint64_t* domains[2];
    const uint64_t* offsets;
    const kirima_fusion_step* steps;
    uint64_t ready, visited, writes, changes;
    kirima_fusion_trace* trace;
} kirima_fusion_batch;
typedef struct kirima_fusion_body {
    uint32_t slot_count, member_count;
    const kirima_fusion_slot* slots;
    const uint32_t* members;
    void (*evaluate)(kirima_context*, kirima_fusion_batch*);
} kirima_fusion_body;
typedef struct kirima_fusion_module {
    kirima_module_table base;
    kirima_service_requirement service;
    kirima_fusion_body fusion;
} kirima_fusion_module;
/* Version 1 permanently embeds the version 1 fusion prefix. */
#define KIRIMA_SERVICE_VARIABLE_SITE 20u
#define KIRIMA_VARIABLE_SITE_VERSION 1u
typedef struct kirima_site_v1 {
    uint32_t process_row, store_ordinal, sir_slot, element;
    uint32_t lsb, width, element_width, domain;
} kirima_site_v1;
typedef struct kirima_site_binding_v1 {
    uint64_t generation, bound_generation;
    const uint64_t* const* elements;
    uint64_t* logical_slot_writes;
} kirima_site_binding_v1;
typedef kirima_status (*kirima_site_resume_v1)(kirima_context*, void* frame,
                                               const kirima_site_binding_v1*);
typedef struct kirima_site_module_v1 {
    kirima_fusion_module prefix;
    kirima_service_requirement site_service;
    uint32_t site_count;
    const kirima_site_v1* sites;
    const kirima_site_resume_v1* entries;
} kirima_site_module_v1;
typedef struct kirima_site_api_v1 {
    uint32_t table_bytes;
} kirima_site_api_v1;

/* Optional service 19 version 2. All memory belongs to the caller. The
 * evaluator may write only the scratch records, their count and status. */
#define KIRIMA_CLOCK_VERSION 2u
typedef struct kirima_clock_api_v2 {
    uint32_t table_bytes;
} kirima_clock_api_v2;
typedef struct kirima_clock_record_v2 {
    uint32_t process, slot, lsb, width;
    uint64_t a, b;
} kirima_clock_record_v2;
enum kirima_clock_status_v2 {
    KIRIMA_CLOCK_COMPLETE = 0,
    KIRIMA_CLOCK_INTERRUPTED = 1,
    KIRIMA_CLOCK_OVERFLOW = 2
};
typedef struct kirima_clock_value_v2 {
    uint64_t a, b;
} kirima_clock_value_v2;
typedef struct kirima_clock_batch_v2 {
    const volatile sig_atomic_t* interrupt;
    const kirima_clock_value_v2* inputs;
    kirima_clock_value_v2 previous;
    kirima_clock_record_v2* records;
    uint32_t capacity, count, status;
} kirima_clock_batch_v2;
typedef struct kirima_clock_domain_v2 {
    uint32_t clocked_count, nba_count, comb_count;
    const uint32_t *clocked, *targets, *comb;
    void (*evaluate)(kirima_clock_batch_v2*);
} kirima_clock_domain_v2;
typedef struct kirima_clock_module_v2 {
    kirima_site_module_v1 prefix;
    kirima_service_requirement service;
    uint32_t domain_count;
    const kirima_clock_domain_v2* domains;
} kirima_clock_module_v2;

/* Optional service 24: the level functions of the static islands. One
 * function evaluates up to 64 members of one island and level. */
#define KIRIMA_SERVICE_LEVEL 24u
#define KIRIMA_LEVEL_VERSION 3u
#define KIRIMA_LEVEL_KERNEL 0u
#define KIRIMA_LEVEL_UNWATCHED UINT32_MAX
#define KIRIMA_LEVEL_QUEUED (UINT32_MAX - 1u)
/* The kinds of functions, in the order in which one level runs them. */
enum kirima_level_kind { KIRIMA_LEVEL_PLAIN, KIRIMA_LEVEL_CLOCKED, KIRIMA_LEVEL_CYCLIC };
/* A nonblocking assignment of a clocked member. A value of more than 64 bits
 * lies at words[a], laid out as in the slot. */
typedef struct kirima_level_nba_v3 {
    uint64_t a, b;
    uint32_t slot, elem, lsb, width;
} kirima_level_nba_v3;
typedef struct kirima_level_api_v3 {
    uint32_t table_bytes;
} kirima_level_api_v3;
typedef struct kirima_level_batch_v3 {
    uint64_t* domains[2];
    const uint64_t* offsets; /* By kernel slot, as is direct. */
    const uint32_t* direct;  /* KERNEL, UNWATCHED or one plus an island. */
    uint64_t* ready;         /* One word per function. */
    uint64_t writes, changes;
    kirima_context* ctx;
    const kirima_kernel_api* kernel;
    uint32_t island; /* One plus the running island, or QUEUED. */
    /* Of a cyclic function: the member that runs, the members that this call
     * may run once they are ready, and the members that completed. */
    uint32_t member;
    uint64_t window, done;
    /* Of a clocked function: its assignments, and the words of wide values. */
    kirima_level_nba_v3* nbas;
    uint64_t* words;
    uint64_t nba_count, word_count;
} kirima_level_batch_v3;
typedef struct kirima_level_function_v3 {
    uint32_t island, level, member_count, kind;
    const uint32_t* members;
    /* Returns the members that completed. A cyclic function takes its members
     * from ready and window as it goes, and clears the bit of each. */
    uint64_t (*evaluate)(kirima_level_batch_v3*, uint64_t members);
    /* Of a clocked function: the most that one call adds to the batch. */
    uint32_t nbas, words;
} kirima_level_function_v3;
typedef struct kirima_level_mark_v3 {
    uint64_t bits, members;
    uint32_t function;
} kirima_level_mark_v3;
typedef struct kirima_level_module_v3 {
    kirima_clock_module_v2 prefix;
    kirima_service_requirement service;
    uint32_t function_count, slot_count;
    const kirima_level_function_v3* functions;
    const uint32_t* first; /* slot_count + 1 positions in marks. */
    const kirima_level_mark_v3* marks;
} kirima_level_module_v3;

typedef const kirima_module_table* (*kirima_module_query_fn)(uint32_t, uint32_t);
const kirima_module_table* kirima_get_module_table(uint32_t kernel_major, uint32_t kernel_minor);
enum kirima_module_status {
    KIRIMA_MODULE_OK,
    KIRIMA_MODULE_INVALID,
    KIRIMA_MODULE_VERSION,
    KIRIMA_MODULE_DESIGN,
    KIRIMA_MODULE_LAYOUT,
    KIRIMA_MODULE_SERVICE
};
/* Host-side check, before registering any model entry. expected_layouts are
 * computed from the verified Design for the model's ordered list of bodies.
 * All pointers are borrowed for this call. The host owns the library lifetime. */
uint32_t kirima_validate_module(const kirima_kernel_api*, const kirima_module_table*,
                                const kirima_model_identity* expected,
                                const kirima_model_layout* expected_layouts, uint32_t body_count);
#ifdef __cplusplus
}
#endif
