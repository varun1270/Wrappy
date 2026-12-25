#include "phone3d_list.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "util/log.h"

void
sc_phone3d_list_init(struct sc_phone3d_list *list) {
    memset(list, 0, sizeof(*list));
    list->category = "";
    list->progress = -1;
}

void
sc_phone3d_list_clear_items(struct sc_phone3d_list *list) {
    for (int i = 0; i < list->count; ++i) {
        free(list->items[i].label);
        free(list->items[i].detail);
    }
    list->count = 0;
    list->shown_count = 0;
}

void
sc_phone3d_list_destroy(struct sc_phone3d_list *list) {
    sc_phone3d_list_clear_items(list);
    free(list->items);
    free(list->shown);
    SDL_DestroySurface(list->image);
}

void
sc_phone3d_list_set_image(struct sc_phone3d_list *list, SDL_Surface *image) {
    SDL_DestroySurface(list->image);
    list->image = image;
    ++list->image_version;
}

void
sc_phone3d_list_reset(struct sc_phone3d_list *list, const char *category,
                      const char *title) {
    sc_phone3d_list_clear_items(list);
    sc_phone3d_list_set_image(list, NULL);
    list->category = category;
    SDL_utf8strlcpy(list->title, title, sizeof(list->title));
    list->message[0] = '\0';
    list->tiles = false;
    list->has_back = false;
    list->searchable = false;
    list->query[0] = '\0';
    for (int i = 0; i < SC_PHONE3D_LIST_BUTTONS; ++i) {
        list->buttons[i] = NULL;
    }
}

struct sc_phone3d_list_item *
sc_phone3d_list_add(struct sc_phone3d_list *list, const char *label,
                    const char *detail, int id) {
    if (list->count == list->cap) {
        int cap = list->cap ? 2 * list->cap : 32;
        struct sc_phone3d_list_item *items =
            realloc(list->items, cap * sizeof(*items));
        if (!items) {
            LOG_OOM();
            return NULL;
        }
        list->items = items;
        int *shown = realloc(list->shown, cap * sizeof(*shown));
        if (!shown) {
            LOG_OOM();
            return NULL;
        }
        list->shown = shown;
        list->cap = cap;
    }

    char *label_copy = strdup(label);
    char *detail_copy = detail ? strdup(detail) : NULL;
    if (!label_copy || (detail && !detail_copy)) {
        LOG_OOM();
        free(label_copy);
        free(detail_copy);
        return NULL;
    }
    struct sc_phone3d_list_item *item = &list->items[list->count++];
    *item = (struct sc_phone3d_list_item) {
        .label = label_copy,
        .detail = detail_copy,
        .id = id,
    };
    return item;
}

void
sc_phone3d_list_filter(struct sc_phone3d_list *list) {
    list->shown_count = 0;
    for (int i = 0; i < list->count; ++i) {
        const struct sc_phone3d_list_item *item = &list->items[i];
        if (!list->query[0] || SDL_strcasestr(item->label, list->query)
                || (item->detail
                        && SDL_strcasestr(item->detail, list->query))) {
            list->shown[list->shown_count++] = i;
        }
    }
}

bool
sc_phone3d_list_type(struct sc_phone3d_list *list, const char *text) {
    if (!list->searchable || !*text) {
        return false;
    }
    size_t len = strlen(list->query);
    size_t added = strlen(text);
    if (len + added >= sizeof(list->query)) {
        return false; // rather than cutting a character
    }
    memcpy(&list->query[len], text, added + 1);
    sc_phone3d_list_filter(list);
    return true;
}

bool
sc_phone3d_list_erase(struct sc_phone3d_list *list) {
    size_t len = strlen(list->query);
    if (!list->searchable || !len) {
        return false;
    }
    // the whole last UTF-8 character
    do {
        --len;
    } while (len && ((unsigned char) list->query[len] & 0xC0) == 0x80);
    list->query[len] = '\0';
    sc_phone3d_list_filter(list);
    return true;
}
