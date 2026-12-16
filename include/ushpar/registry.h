#ifndef USP_REGISTRY_H
#define USP_REGISTRY_H

#include <ushpar/evaluation.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Zero-initialize a registry and freeze it once. All definitions and their
   nested arrays and strings are immutable host data borrowed for the life of
   the registry and its instances. Functions leave outputs intact on failure.
   Errors and source maps are optional. A descriptor never grants authority. */

enum {
    USP_PROVIDERS = 64,
    USP_FIELDS = 32,
    USP_ACTIONS = 16,
    USP_CHILD_SLOTS = 16,
};

typedef enum usp_presence { USP_DEFAULT, USP_REQUIRED, USP_HOST_DEFAULT } usp_presence;
typedef enum usp_form { USP_EITHER, USP_LITERAL_ONLY, USP_EXPRESSION_ONLY } usp_form;

typedef struct usp_field {
    const char *name;
    const char *unit;
    usp_expr_value initial;
    double minimum, maximum;
    uint64_t permitted_signals;
    usp_presence presence;
    usp_form form;
    bool host_clamps_expression;
} usp_field;

typedef struct usp_action_spec {
    const char *name;
    bool has_argument;
    usp_expr_type argument;
} usp_action_spec;

typedef struct usp_child_slot {
    const char *name;
    const char *role;
    uint16_t minimum, maximum;
} usp_child_slot;

typedef struct usp_contract {
    const char *kind;
    uint32_t version;
    const char *role;
    const usp_field *fields;
    size_t field_count;
    const usp_signal *signal_specs;
    size_t signal_count;
    const usp_action_spec *actions;
    size_t action_count;
    const usp_child_slot *children;
    size_t child_count;
} usp_contract;

typedef struct usp_provider {
    const char *owner;
    const usp_contract *contract;
    const char *const *capabilities;
    size_t capability_count;
    const char *fallback_owner;
} usp_provider;

typedef struct usp_registry {
    const usp_provider *entries[USP_PROVIDERS];
    const usp_provider *available[USP_PROVIDERS];
    size_t count;
    bool frozen;
} usp_registry;

typedef enum usp_origin { USP_ABSENT, USP_PARAMETER, USP_BINDING } usp_origin;
typedef struct usp_field_ref {
    usp_origin origin;
    uint16_t index;
    uint64_t signal_mask;
} usp_field_ref;

typedef struct usp_instance {
    const usp_program *program;
    const usp_provider *requested;
    const usp_provider *provider;
    uint16_t site;
    usp_field_ref fields[USP_FIELDS];
} usp_instance;

typedef struct usp_child {
    const char *slot;
    const usp_instance *instance;
} usp_child;

bool usp_registry_freeze(usp_registry *registry, const usp_provider *providers, size_t count,
                         const char *const *capabilities, size_t capability_count, usp_error *error);
const usp_provider *usp_registry_find(const usp_registry *registry, const char *owner, const char *kind,
                                      uint32_t version);

/* Bind one site from a borrowed, immutable program. Masks in a field use contract signal order.
   Resolved masks use program signal order. Version selection belongs to the host. */
bool usp_registry_bind(const usp_registry *registry, const char *owner, uint32_t version, const usp_program *program,
                       const usp_map *map, size_t site, usp_instance *out, usp_error *error);
bool usp_instance_read(const usp_instance *instance, size_t field, const usp_evaluation *evaluation,
                       usp_expr_value *out);
/* Checks the payload only. The host still decides whether the action is allowed. */
bool usp_instance_accepts(const usp_instance *instance, const char *action, const usp_expr_value *argument);
bool usp_instance_children(const usp_instance *parent, const usp_child *children, size_t count, usp_error *error);

#ifdef __cplusplus
}
#endif
#endif
