/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "apps.h"

void project_clear(int id);
void project_open(void);
void project_draw(Rect area);
void project_click(int action);
void project_key(int key,int mods,const char *clipboard);
void project_rename(const char *before,const char *after);
void project_label(char *buffer,int size);
RunRequest *project_current(int mode);
