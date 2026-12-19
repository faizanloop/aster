/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define WEB_SOURCE_MAX 8192
#define WEB_TEXT_MAX 4096
#define WEB_LINK_MAX 8
#define WEB_NAME_MAX 24
typedef struct {
    uint32_t background, ink, heading;
    unsigned padding;
    char body[WEB_TEXT_MAX];
    unsigned link_count;
    char links[WEB_LINK_MAX][WEB_NAME_MAX];
} WebDoc;
/* Inert document subset. No resource loader or executable content. */
int web_document(const char *source, size_t length, WebDoc *doc);

int web_local_name(const char *name,size_t length);
