#ifndef MENUTABLE_H
#define MENUTABLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* In-memory rTblMenuOption: the root holds an MtArray of categories, each
 * category an MtArray of tabs, each tab of captions, each caption of rows.
 * Every node keeps its message id at +8 and its children array at +0xC. */
#define MENU_ROOT_CATEGORIES 0x68u
#define MENU_NODE_ID 0x08u
#define MENU_NODE_CHILDREN 0x0Cu
#define MENU_ARRAY_LENGTH 0x04u
#define MENU_ARRAY_MAX 0x08u
#define MENU_ARRAY_ITEMS 0x10u
#define MENU_ROW_SORT 0x04u
#define MENU_ROW_ID 0x08u
#define MENU_ROW_CTRL 0x0Cu
#define MENU_ARRAY_LIMIT 256u

#define MENU_CTRL_BUTTON 3u

typedef struct MenuOps {
    void *ctx;
    int (*read32)(void *ctx, uint32_t addr, uint32_t *value);
    int (*write32)(void *ctx, uint32_t addr, uint32_t value);
    /* Creates an empty row object of the same class as template_row. */
    uint32_t (*new_row)(void *ctx, uint32_t template_row);
    /* Allocates and frees MtArray pointer storage the way the game does. */
    uint32_t (*alloc_items)(void *ctx, uint32_t bytes);
    void (*free_items)(void *ctx, uint32_t items);
} MenuOps;

typedef struct MenuRowSpec {
    uint32_t category;
    uint32_t tab;
    uint32_t caption;
    uint32_t after_row;
    uint32_t row_id;
    uint32_t ctrl_type;
} MenuRowSpec;

typedef enum MenuRowResult {
    MENU_ROW_ADDED,
    MENU_ROW_PRESENT,
    MENU_ROW_NO_CAPTION,
    MENU_ROW_NO_ANCHOR,
    MENU_ROW_BAD_TABLE,
    MENU_ROW_FAILED
} MenuRowResult;

uint32_t menu_find_child(const MenuOps *ops, uint32_t array, uint32_t id);
uint32_t menu_find_rows(const MenuOps *ops, uint32_t table, const MenuRowSpec *spec);
MenuRowResult menu_add_row(const MenuOps *ops, uint32_t table, const MenuRowSpec *spec);
const char *menu_row_result_name(MenuRowResult result);

#ifdef __cplusplus
}
#endif

#endif
