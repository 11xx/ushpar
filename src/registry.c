#include <ushpar/registry.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef __FAST_MATH__
#error "ushpar requires finite value checks"
#endif

static bool fail(usp_error *e, const usp_span *at, const char *why, const char *name) {
    if (e) {
        e->where = at ? *at : (usp_span){0};
        snprintf(e->message, sizeof e->message, "%s %.40s", why, name ? name : "");
    }
    return false;
}

static bool identifier(const char *name) {
    if (!name || *name < 'a' || *name > 'z') {
        return false;
    }
    for (size_t i = 1; i < USP_NAME; ++i) {
        char c = name[i];
        if (!c) {
            return true;
        }
        if (!(c == '_' || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return false;
}

static bool contains(const char *const *names, size_t count, const char *name) {
    for (size_t i = 0; i < count; ++i) {
        if (!strcmp(names[i], name)) {
            return true;
        }
    }
    return false;
}

static bool capabilities_valid(const char *const *names, size_t count) {
    if (count > USP_PACKAGE_CAP_MAX || (count && !names)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!identifier(names[i]) || contains(names, i, names[i])) {
            return false;
        }
    }
    return true;
}

static bool matches(const usp_field *field, usp_expr_value v) {
    if (v.type != field->initial.type) {
        return false;
    }
    switch (v.type) {
    case USP_EXPR_SCALAR:
        return isfinite(v.scalar) && v.scalar >= field->minimum && v.scalar <= field->maximum;
    case USP_EXPR_BOOL:
        return true;
    case USP_EXPR_RGB:
        return v.rgb.r >= 0 && v.rgb.r <= 1 && v.rgb.g >= 0 && v.rgb.g <= 1 && v.rgb.b >= 0 && v.rgb.b <= 1;
    }
    return false;
}

static bool reserved(const char *name) {
    return !strcmp(name, "true") || !strcmp(name, "false") || !strcmp(name, "pi") || !strcmp(name, "tau");
}

static bool valid_field(const usp_field *f, size_t n) {
    if (!identifier(f->name) || (f->unit && !identifier(f->unit)) || (unsigned)f->initial.type > USP_EXPR_RGB ||
        (unsigned)f->presence > USP_HOST_DEFAULT || (unsigned)f->form > USP_EXPRESSION_ONLY ||
        (n < 64 && (f->permitted_signals >> n)) || !isfinite(f->minimum) || !isfinite(f->maximum) ||
        f->minimum > f->maximum) {
        return false;
    }
    if (f->form == USP_LITERAL_ONLY &&
        (f->initial.type != USP_EXPR_SCALAR || f->permitted_signals || reserved(f->name))) {
        return false;
    }
    if (f->host_clamps_expression && (f->form == USP_LITERAL_ONLY || f->initial.type != USP_EXPR_SCALAR)) {
        return false;
    }
    if (f->initial.type != USP_EXPR_SCALAR && (f->minimum != 0 || f->maximum != 0 || f->unit)) {
        return false;
    }
    return f->presence != USP_DEFAULT || matches(f, f->initial);
}

static bool valid_contract(const usp_contract *c, usp_error *error) {
    if (!c || !identifier(c->kind) || !identifier(c->role) || !c->version || c->field_count > USP_FIELDS ||
        (c->field_count && !c->fields) || c->signal_count > USP_SIGNALS || (c->signal_count && !c->signal_specs) ||
        c->action_count > USP_ACTIONS || (c->action_count && !c->actions) || c->child_count > USP_CHILD_SLOTS ||
        (c->child_count && !c->children)) {
        return fail(error, NULL, "Invalid component contract", NULL);
    }
    const char *seen[USP_SIGNALS];
    for (size_t i = 0; i < c->field_count; ++i) {
        const usp_field *f = &c->fields[i];
        if (!valid_field(f, c->signal_count) || contains(seen, i, f->name)) {
            return fail(error, NULL, "Invalid or duplicate property", f->name);
        }
        seen[i] = f->name;
    }
    for (size_t i = 0; i < c->signal_count; ++i) {
        const usp_signal *s = &c->signal_specs[i];
        if (!identifier(s->name) || reserved(s->name) || (unsigned)s->type > USP_EXPR_RGB ||
            contains(seen, i, s->name)) {
            return fail(error, NULL, "Invalid or duplicate signal", s->name);
        }
        for (size_t j = 0; j < c->field_count; ++j) {
            if (c->fields[j].form == USP_LITERAL_ONLY && !strcmp(s->name, c->fields[j].name)) {
                return fail(error, NULL, "Signal shadows parameter", s->name);
            }
        }
        seen[i] = s->name;
    }
    for (size_t i = 0; i < c->action_count; ++i) {
        const usp_action_spec *a = &c->actions[i];
        if (!identifier(a->name) || (unsigned)a->argument > USP_EXPR_RGB || contains(seen, i, a->name)) {
            return fail(error, NULL, "Invalid or duplicate action", a->name);
        }
        seen[i] = a->name;
    }
    for (size_t i = 0; i < c->child_count; ++i) {
        const usp_child_slot *s = &c->children[i];
        if (!identifier(s->name) || !identifier(s->role) || s->minimum > s->maximum || !s->maximum ||
            contains(seen, i, s->name)) {
            return fail(error, NULL, "Invalid or duplicate child slot", s->name);
        }
        seen[i] = s->name;
    }
    return true;
}

static size_t find(const usp_registry *r, const char *owner, const char *kind, uint32_t version) {
    for (size_t i = 0; i < r->count; ++i) {
        const usp_provider *p = r->entries[i];
        if (p->contract->version == version && !strcmp(owner, p->owner) && !strcmp(kind, p->contract->kind)) {
            return i;
        }
    }
    return r->count;
}

const usp_provider *usp_registry_find(const usp_registry *r, const char *owner, const char *kind, uint32_t version) {
    if (!r || !r->frozen || !identifier(owner) || !identifier(kind)) {
        return NULL;
    }
    size_t i = find(r, owner, kind, version);
    return i < r->count ? r->entries[i] : NULL;
}

bool usp_registry_freeze(usp_registry *r, const usp_provider *providers, size_t count, const char *const *caps,
                         size_t cap_count, usp_error *error) {
    if (!r || r->frozen || count > USP_PROVIDERS || (count && !providers) || !capabilities_valid(caps, cap_count)) {
        return fail(error, NULL, "Invalid or frozen registry", NULL);
    }
    usp_registry next = {0};
    for (size_t i = 0; i < count; ++i) {
        const usp_provider *p = &providers[i];
        const usp_contract *c = p->contract;
        if (!identifier(p->owner) || !capabilities_valid(p->capabilities, p->capability_count) ||
            (p->fallback_owner && !identifier(p->fallback_owner))) {
            return fail(error, NULL, "Invalid provider", p->owner);
        }
        if (!valid_contract(c, error)) {
            return false;
        }
        if (find(&next, p->owner, c->kind, c->version) < i) {
            return fail(error, NULL, "Duplicate component", c->kind);
        }
        next.entries[i] = next.available[i] = p;
        ++next.count;
        for (size_t j = 0; j < p->capability_count; ++j) {
            if (!contains(caps, cap_count, p->capabilities[j])) {
                next.available[i] = NULL;
            }
        }
    }
    for (size_t i = 0; i < count; ++i) {
        const usp_provider *p = next.entries[i];
        if (p->fallback_owner) {
            const usp_contract *c = p->contract;
            size_t j = find(&next, p->fallback_owner, c->kind, c->version);
            if (j == count || next.entries[j]->contract != c || next.entries[j]->fallback_owner) {
                return fail(error, NULL, "Missing, incompatible or nested fallback for", c->kind);
            }
            if (!next.available[i]) {
                next.available[i] = next.available[j];
            }
        }
    }
    next.frozen = true;
    *r = next;
    return true;
}

static bool dependencies(const usp_contract *c, const usp_program *p, const usp_expr *expr, const usp_field *f,
                         usp_field_ref *ref) {
    if (!expr->count || expr->count > USP_EXPR_MAX_OPS || expr->dep_count > USP_EXPR_MAX_OPS) {
        return false;
    }
    for (size_t j = 0; j < expr->count; ++j) {
        const usp_expr_instruction *op = &expr->code[j];
        if (op->op != USP_EXPR_LOAD) {
            continue;
        }
        if (op->index >= p->signal_count) {
            if (op->index >= p->signal_count + p->param_count) {
                return false;
            }
            continue;
        }
        const usp_signal *s = &p->signal_specs[op->index];
        size_t i = 0;
        while (i < c->signal_count && strncmp(s->name, c->signal_specs[i].name, USP_NAME)) {
            ++i;
        }
        if (i == c->signal_count || s->type != c->signal_specs[i].type ||
            !(f->permitted_signals & (UINT64_C(1) << i))) {
            return false;
        }
        ref->signal_mask |= UINT64_C(1) << op->index;
    }
    return true;
}

static bool resolve_fields(usp_instance *instance, const usp_program *p, const usp_map *map, usp_error *error) {
    const usp_contract *c = instance->provider->contract;
    for (size_t i = 0; i < p->param_count + p->binding_count; ++i) {
        bool literal = i < p->param_count;
        size_t index = literal ? i : i - p->param_count;
        const usp_param *param = literal ? &p->params[index] : NULL;
        const usp_binding *binding = literal ? NULL : &p->bindings[index];
        if ((literal ? param->site : binding->site) != instance->site) {
            continue;
        }
        const usp_span *span = !map ? NULL : (literal ? &map->params[index] : &map->bindings[index]);
        const char *name = literal ? param->name : binding->name;
        size_t j = 0;
        while (j < c->field_count && strncmp(name, c->fields[j].name, USP_NAME)) {
            ++j;
        }
        if (j == c->field_count || instance->fields[j].origin != USP_ABSENT) {
            return fail(error, span, "Unknown or duplicate property", name);
        }
        const usp_field *f = &c->fields[j];
        usp_field_ref *ref = &instance->fields[j];
        if (literal) {
            if (f->form == USP_EXPRESSION_ONLY || f->initial.type != USP_EXPR_SCALAR ||
                !matches(f, (usp_expr_value){.scalar = param->value}) || !isfinite(param->minimum) ||
                !isfinite(param->maximum) || param->minimum < f->minimum || param->maximum > f->maximum ||
                param->minimum > param->value || param->maximum < param->value) {
                return fail(error, span, "Wrong property form or bounds", name);
            }
            ref->origin = USP_PARAMETER;
            ref->index = (uint16_t)(p->signal_count + index);
        } else {
            if (f->form == USP_LITERAL_ONLY || f->initial.type != binding->expr.type ||
                !dependencies(c, p, &binding->expr, f, ref)) {
                return fail(error, span, "Wrong binding type, form or signal for", name);
            }
            const usp_expr_instruction *op = binding->expr.code;
            if (!f->host_clamps_expression && binding->expr.count == 1 && op->op == USP_EXPR_LITERAL &&
                f->initial.type == USP_EXPR_SCALAR && !matches(f, (usp_expr_value){.scalar = op->scalar})) {
                return fail(error, span, "Constant out of range for", name);
            }
            ref->origin = USP_BINDING;
            ref->index = (uint16_t)index;
        }
    }
    for (size_t j = 0; j < c->field_count; ++j) {
        if (c->fields[j].presence == USP_REQUIRED && instance->fields[j].origin == USP_ABSENT) {
            return fail(error, map ? &map->sites[instance->site] : NULL, "Missing required property",
                        c->fields[j].name);
        }
    }
    return true;
}

bool usp_registry_bind(const usp_registry *r, const char *owner, uint32_t version, const usp_program *p,
                       const usp_map *map, size_t site, usp_instance *out, usp_error *error) {
    if (!r || !r->frozen || !identifier(owner) || !p || site >= p->site_count || !out || p->site_count > USP_SITES ||
        p->signal_count > USP_SIGNALS || p->param_count > USP_PARAMS || p->binding_count > USP_BINDINGS ||
        !identifier(p->sites[site].kind)) {
        return fail(error, NULL, "Invalid instance request", NULL);
    }
    const char *kind = p->sites[site].kind;
    size_t i = find(r, owner, kind, version);
    if (i == r->count || !r->available[i]) {
        return fail(error, map ? &map->sites[site] : NULL,
                    i == r->count ? "Unknown component or version" : "Missing capability for", kind);
    }
    usp_instance next = {.program = p, .requested = r->entries[i], .provider = r->available[i], .site = (uint16_t)site};
    if (!resolve_fields(&next, p, map, error)) {
        return false;
    }
    *out = next;
    return true;
}

bool usp_instance_read(const usp_instance *in, size_t field, const usp_evaluation *evaluation, usp_expr_value *out) {
    if (!in || !out || !in->provider || field >= in->provider->contract->field_count) {
        return false;
    }
    const usp_field *f = &in->provider->contract->fields[field];
    const usp_field_ref *ref = &in->fields[field];
    usp_expr_value v = f->initial;
    if (ref->origin != USP_ABSENT) {
        if (!evaluation || !evaluation->ready || evaluation->program != in->program) {
            return false;
        }
        const usp_values *values = &evaluation->values;
        v = ref->origin == USP_PARAMETER ? values->inputs[ref->index] : values->outputs[ref->index];
    } else if (f->presence != USP_DEFAULT) {
        return false;
    }
    bool host_range = ref->origin == USP_BINDING && f->host_clamps_expression;
    if (host_range ? (v.type != USP_EXPR_SCALAR || !isfinite(v.scalar)) : !matches(f, v)) {
        return false;
    }
    *out = v;
    return true;
}

bool usp_instance_accepts(const usp_instance *in, const char *action, const usp_expr_value *arg) {
    if (!in || !in->provider || !identifier(action)) {
        return false;
    }
    const usp_contract *c = in->provider->contract;
    for (size_t i = 0; i < c->action_count; ++i) {
        const usp_action_spec *a = &c->actions[i];
        if (!strcmp(a->name, action)) {
            usp_field payload = {.initial = {.type = a->argument}, .minimum = -DBL_MAX, .maximum = DBL_MAX};
            return a->has_argument ? (arg && matches(&payload, *arg)) : !arg;
        }
    }
    return false;
}

bool usp_instance_children(const usp_instance *parent, const usp_child *children, size_t count, usp_error *error) {
    if (!parent || !parent->provider || !parent->program || parent->site >= USP_SITES || count >= USP_SITES ||
        (count && !children)) {
        return fail(error, NULL, "Invalid child list", NULL);
    }
    const usp_contract *c = parent->provider->contract;
    bool used[USP_SITES] = {0};
    used[parent->site] = true;
    uint16_t totals[USP_CHILD_SLOTS] = {0};
    for (size_t i = 0; i < count; ++i) {
        const usp_child *child = &children[i];
        if (!identifier(child->slot) || !child->instance || !child->instance->provider ||
            child->instance->program != parent->program || child->instance->site >= USP_SITES ||
            used[child->instance->site]) {
            return fail(error, NULL, "Invalid child", NULL);
        }
        size_t j = 0;
        while (j < c->child_count && strcmp(c->children[j].name, child->slot)) {
            ++j;
        }
        if (j == c->child_count || strcmp(c->children[j].role, child->instance->provider->contract->role) ||
            totals[j] >= c->children[j].maximum) {
            return fail(error, NULL, "Invalid or full slot", child->slot);
        }
        used[child->instance->site] = true;
        ++totals[j];
    }
    for (size_t j = 0; j < c->child_count; ++j) {
        if (totals[j] < c->children[j].minimum) {
            return fail(error, NULL, "Missing child for", c->children[j].name);
        }
    }
    return true;
}
