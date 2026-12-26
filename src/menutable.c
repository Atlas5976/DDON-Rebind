#include "menutable.h"

#include <stddef.h>

static int read_array(const MenuOps *ops, uint32_t array, uint32_t *length, uint32_t *max, uint32_t *items) {
    if (!array || !ops->read32(ops->ctx, array + MENU_ARRAY_LENGTH, length) ||
        !ops->read32(ops->ctx, array + MENU_ARRAY_MAX, max) ||
        !ops->read32(ops->ctx, array + MENU_ARRAY_ITEMS, items)) {
        return 0;
    }
    if (*length > MENU_ARRAY_LIMIT || *max < *length || (*length && !*items)) {
        return 0;
    }
    return 1;
}

uint32_t menu_find_child(const MenuOps *ops, uint32_t array, uint32_t id) {
    uint32_t length;
    uint32_t max;
    uint32_t items;
    uint32_t i;
    if (!read_array(ops, array, &length, &max, &items)) {
        return 0;
    }
    for (i = 0; i < length; i++) {
        uint32_t node;
        uint32_t node_id;
        if (!ops->read32(ops->ctx, items + i * 4, &node) || !node ||
            !ops->read32(ops->ctx, node + MENU_NODE_ID, &node_id)) {
            return 0;
        }
        if (node_id == id) {
            return node;
        }
    }
    return 0;
}

uint32_t menu_find_rows(const MenuOps *ops, uint32_t table, const MenuRowSpec *spec) {
    uint32_t category;
    uint32_t tab;
    uint32_t caption;
    if (!table) {
        return 0;
    }
    category = menu_find_child(ops, table + MENU_ROOT_CATEGORIES, spec->category);
    tab = category ? menu_find_child(ops, category + MENU_NODE_CHILDREN, spec->tab) : 0;
    caption = tab ? menu_find_child(ops, tab + MENU_NODE_CHILDREN, spec->caption) : 0;
    return caption ? caption + MENU_NODE_CHILDREN : 0;
}

MenuRowResult menu_add_row(const MenuOps *ops, uint32_t table, const MenuRowSpec *spec) {
    uint32_t rows = menu_find_rows(ops, table, spec);
    uint32_t length;
    uint32_t max;
    uint32_t items;
    uint32_t list[MENU_ARRAY_LIMIT + 1];
    uint32_t sorts[MENU_ARRAY_LIMIT];
    uint32_t anchor = MENU_ARRAY_LIMIT;
    uint32_t anchor_sort = 0;
    uint32_t row;
    uint32_t storage;
    uint32_t i;
    if (!rows) {
        return MENU_ROW_NO_CAPTION;
    }
    if (!read_array(ops, rows, &length, &max, &items)) {
        return MENU_ROW_BAD_TABLE;
    }
    for (i = 0; i < length; i++) {
        uint32_t id;
        if (!ops->read32(ops->ctx, items + i * 4, &list[i]) || !list[i] ||
            !ops->read32(ops->ctx, list[i] + MENU_ROW_ID, &id) ||
            !ops->read32(ops->ctx, list[i] + MENU_ROW_SORT, &sorts[i])) {
            return MENU_ROW_BAD_TABLE;
        }
        if (id == spec->row_id) {
            return MENU_ROW_PRESENT;
        }
        if (id == spec->after_row) {
            anchor = i;
            anchor_sort = sorts[i];
        }
    }
    if (anchor == MENU_ARRAY_LIMIT) {
        return MENU_ROW_NO_ANCHOR;
    }

    row = ops->new_row(ops->ctx, list[anchor]);
    if (!row || !ops->write32(ops->ctx, row + MENU_ROW_SORT, anchor_sort + 1) ||
        !ops->write32(ops->ctx, row + MENU_ROW_ID, spec->row_id) ||
        !ops->write32(ops->ctx, row + MENU_ROW_CTRL, spec->ctrl_type)) {
        return MENU_ROW_FAILED;
    }
    for (i = length; i > anchor + 1; i--) {
        list[i] = list[i - 1];
    }
    list[anchor + 1] = row;

    storage = max > length ? items : ops->alloc_items(ops->ctx, (length + 1) * 4);
    if (!storage) {
        return MENU_ROW_FAILED;
    }
    for (i = 0; i <= length; i++) {
        if (!ops->write32(ops->ctx, storage + i * 4, list[i])) {
            return MENU_ROW_FAILED;
        }
    }
    for (i = 0; i < length; i++) {
        if (sorts[i] > anchor_sort) {
            uint32_t at = i > anchor ? i + 1 : i;
            ops->write32(ops->ctx, list[at] + MENU_ROW_SORT, sorts[i] + 1);
        }
    }
    if (storage != items) {
        ops->write32(ops->ctx, rows + MENU_ARRAY_ITEMS, storage);
        ops->write32(ops->ctx, rows + MENU_ARRAY_MAX, length + 1);
    }
    ops->write32(ops->ctx, rows + MENU_ARRAY_LENGTH, length + 1);
    if (storage != items && items) {
        ops->free_items(ops->ctx, items);
    }
    return MENU_ROW_ADDED;
}

const char *menu_row_result_name(MenuRowResult result) {
    switch (result) {
    case MENU_ROW_ADDED:
        return "added";
    case MENU_ROW_PRESENT:
        return "already present";
    case MENU_ROW_NO_CAPTION:
        return "caption not found";
    case MENU_ROW_NO_ANCHOR:
        return "anchor row not found";
    case MENU_ROW_BAD_TABLE:
        return "table did not look right";
    case MENU_ROW_FAILED:
        return "allocation or write failed";
    }
    return "unknown";
}
