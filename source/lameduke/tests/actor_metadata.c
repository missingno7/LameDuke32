/* Portable harness for the production cell storage, with a test CON image. */
#include "ld_actor_state.h"
#include "ld_con_ref.h"
#include "ld_host.h"
#include <stdlib.h>

int32_t script[LD_CON_SCRIPT_WORDS];
static ld_con_metadata metadata;
static uint32_t projection_base;

void ld_fatal(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(3);
}

uint32_t ld_con_reference_base(void) { return projection_base; }
uint32_t ld_con_reference_bits(uint32_t index)
{
    return ld_con_reference_base() + index * (uint32_t)sizeof(*script);
}

const ld_con_metadata *ld_con_compiled_metadata(void) { return &metadata; }
int ld_con_observe_script_word(uint32_t index, ld_con_value *out)
{
    return ld_con_observe(metadata.words[index], (uint32_t)script[index],
                          ld_con_reference_base(), sizeof(*script), out);
}

static void check(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "actor metadata: %s\n", message);
        exit(1);
    }
}

static void check_spans(void)
{
    const ld_con_value reference = {LD_CON_SCRIPT_REFERENCE, 17};
    unsigned unresolved = ld_actor_unresolved_count();
    metadata.words[0] = reference;
    script[0] = (int32_t)ld_con_reference_bits(reference.value);
    LD_ACTOR_SCALAR(hittype[0][1]) = 0;
    LD_ACTOR_SCALAR(hittype[0][4]) = 0;
    check(ld_actor_script_span(0, 1, LD_ACTOR_MOVE_WORDS) == NULL &&
          ld_actor_script_span(0, 4, LD_ACTOR_ACTION_WORDS) == NULL &&
          ld_actor_unresolved_count() == unresolved, "scalar zero is silent null");

    check(LD_ACTOR_SCRIPT(hittype[0][4], 0) == script[0], "copy from a CON word");
    check(ld_actor_script_span(0, 4, LD_ACTOR_ACTION_WORDS) == script + reference.value,
          "tagged reference resolves to action words");
    LD_ACTOR_SCALAR(hittype[0][4]) = script[0];
    ld_con_value observed;
    check(ld_actor_observe_cell(0, 4, &observed) == LD_CON_OBSERVATION_OK &&
          observed.kind == LD_CON_SCALAR && observed.value == (uint32_t)script[0],
          "address-like scalar observes as exact bits");
    check(ld_actor_script_span(0, 4, LD_ACTOR_ACTION_WORDS) == NULL &&
          ld_actor_unresolved_count() == ++unresolved, "address-like scalar is unresolved");

    LD_ACTOR_SCRIPT(hittype[0][4], 0);
    LD_ACTOR_MODIFY(hittype[0][4]) = -hittype[0][4];
    LD_ACTOR_COPY(hittype[0][1], hittype[0][4]);
    check(ld_actor_cell_type(0, 1)->kind == LD_CON_ADDRESS_EXPRESSION &&
          (uint32_t)hittype[0][1] == UINT32_C(0) - (uint32_t)script[0] &&
          ld_actor_script_span(0, 1, LD_ACTOR_MOVE_WORDS) == NULL &&
          ld_actor_unresolved_count() == ++unresolved, "copied negation is unresolved");

    const ld_con_value last_move = {LD_CON_SCRIPT_REFERENCE, LD_CON_SCRIPT_WORDS - LD_ACTOR_MOVE_WORDS};
    check(ld_actor_import_cell(0, 1, last_move, (int32_t)ld_con_reference_bits(last_move.value)),
          "reference with exactly two words left imports");
    check(ld_actor_script_span(0, 1, LD_ACTOR_MOVE_WORDS) == script + last_move.value,
          "span ending at buffer limit fits");
    check(ld_actor_script_span(0, 1, LD_ACTOR_ACTION_WORDS) == NULL &&
          ld_actor_unresolved_count() == ++unresolved, "too-short action span is unresolved");

    LD_ACTOR_SCALAR(hittype[0][0]) = 0;
    ld_actor_legacy_read_result(1);
    LD_ACTOR_COPY(hittype[0][4], hittype[0][0]);
    check(ld_actor_observe_cell(0, 4, &observed) == LD_ACTOR_OBSERVATION_UNCLASSIFIED &&
          ld_actor_script_span(0, 4, LD_ACTOR_ACTION_WORDS) == NULL &&
          ld_actor_unresolved_count() == ++unresolved, "unclassified zero is unresolved");
    check(ld_actor_modified_type(*ld_actor_cell_type(0, 4)).kind == LD_ACTOR_UNCLASSIFIED,
          "arithmetic keeps unknown provenance");
    check(ld_actor_observe_value((ld_con_value){LD_ACTOR_UNCLASSIFIED, 1}, 0, &observed) ==
          LD_CON_OBSERVATION_INVALID, "unknown tag has no payload");
    check(ld_actor_observe_value((ld_con_value){LD_ACTOR_UNCLASSIFIED, 0}, 0, NULL) ==
          LD_CON_OBSERVATION_INVALID, "observation requires an output");
}

static void check_save_cells(void)
{
    const int32_t reference_bits = (int32_t)ld_con_reference_bits(17);
    const int32_t final_bits = (int32_t)ld_con_reference_bits(LD_CON_SCRIPT_WORDS - 1);
    const struct {
        ld_con_value type;
        int32_t bits;
    } valid[] = {
        {{LD_CON_SCALAR, 0}, 0},
        {{LD_CON_SCALAR, 0}, INT32_MIN},
        {{LD_CON_SCALAR, 0}, -1},
        {{LD_CON_SCALAR, 0}, reference_bits},
        {{LD_CON_ADDRESS_EXPRESSION, 0}, 0},
        {{LD_CON_ADDRESS_EXPRESSION, 0}, reference_bits},
        {{LD_CON_SCRIPT_REFERENCE, 17}, reference_bits},
        {{LD_CON_SCRIPT_REFERENCE, LD_CON_SCRIPT_WORDS - 1}, final_bits},
    }, invalid[] = {
        {{LD_CON_SCALAR, 1}, 0},
        {{LD_CON_ADDRESS_EXPRESSION, 1}, 0},
        {{LD_ACTOR_UNCLASSIFIED, 0}, reference_bits},
        {{UINT32_MAX, 0}, 0},
        {{LD_CON_SCRIPT_REFERENCE, 18}, reference_bits},
        {{LD_CON_SCRIPT_REFERENCE, LD_CON_SCRIPT_WORDS}, (int32_t)ld_con_reference_bits(LD_CON_SCRIPT_WORDS)},
        {{LD_CON_SCRIPT_REFERENCE, UINT32_MAX}, reference_bits},
    };
    ld_con_value type;
    int32_t bits;
    for (unsigned i = 0; i < sizeof(valid)/sizeof(valid[0]); ++i) {
        check(ld_actor_import_cell(3, 4, valid[i].type, valid[i].bits), "valid save cell imports");
        ld_actor_export_cell(3, 4, &type, NULL);
        ld_actor_export_cell(3, 4, NULL, &bits);
        check(type.kind == valid[i].type.kind && type.value == valid[i].type.value &&
              bits == valid[i].bits, "save round trip preserves exact bits and tag");
    }
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
        check(!ld_actor_import_cell(3, 4, invalid[i].type, invalid[i].bits), "invalid save cell rejected");
        ld_actor_export_cell(3, 4, &type, &bits);
        check(type.kind == LD_CON_SCRIPT_REFERENCE && type.value == LD_CON_SCRIPT_WORDS - 1 &&
              bits == final_bits, "failed import preserves destination");
    }
    check(!ld_actor_import_cell(LD_ACTOR_ROWS, 0, valid[0].type, 0) &&
          !ld_actor_import_cell(0, LD_ACTOR_CELLS, valid[0].type, 0), "out-of-range cells rejected");
}

int main(void)
{
    check(sizeof(hittype) == 4096u * 5u * 4u, "fixed actor-cell storage size");
    const uint32_t bases[] = {LD_CON_HISTORICAL_SCRIPT_BASE, UINT32_C(0xf0000000)};
    for (unsigned i = 0; i < sizeof(bases)/sizeof(bases[0]); ++i) {
        projection_base = bases[i];
        check_spans();
        check_save_cells();
    }
    puts("actor metadata passed: fixed-width spans, provenance, and validated save cells");
    return 0;
}
