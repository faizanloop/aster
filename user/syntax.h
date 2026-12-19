/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "languages.h"
#include "ui.h"
enum Token { NORMAL_TEXT, KEYWORD, LITERAL, NUMBER, COMMENT, CALL, DIRECTIVE, TYPE, PUNCT };
enum { TEXT_MODE=-1 };
int identifier(char c);
void tokenize(const char *source, int mode, uint8_t *tokens);
int matching_pair(const char *source,const uint8_t *tokens,int n,int at);
Color token_color(int type,int dark);
const char *file_suffix(int mode);
const char *language_words(int mode);
