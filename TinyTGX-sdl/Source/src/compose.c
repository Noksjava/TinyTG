#include "compose.h"
#include "notify.h"
#include "threads.h"
#include "requests.h"
#include "state.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const emoji_category_names[] = {
    "SMILEYS",
    "PEOPLE",
    "HEARTS",
    "NATURE",
    "FOOD",
    "ACTIVITY",
    "TRAVEL",
    "OBJECTS",
    "SYMBOLS"
};

static const char *const emoji_category_lists[] = {
    "\xF0\x9F\x98\x80 \xF0\x9F\x98\x83 \xF0\x9F\x98\x84 \xF0\x9F\x98\x81 \xF0\x9F\x98\x86 \xF0\x9F\x98\x85 \xF0\x9F\xA4\xA3 \xF0\x9F\x98\x82 \xF0\x9F\x99\x82 \xF0\x9F\x99\x83 \xF0\x9F\x98\x89 \xF0\x9F\x98\x8A \xF0\x9F\x98\x87 \xF0\x9F\xA5\xB0 \xF0\x9F\x98\x8D \xF0\x9F\xA4\xA9 \xF0\x9F\x98\x98 \xF0\x9F\x98\x97 \xF0\x9F\x98\x9A \xF0\x9F\x98\x8B \xF0\x9F\x98\x9B \xF0\x9F\x98\x9C \xF0\x9F\xA4\xAA \xF0\x9F\x98\x9D \xF0\x9F\xA4\x91 \xF0\x9F\xA4\x97 \xF0\x9F\xA4\xAD \xF0\x9F\xA4\xAB \xF0\x9F\xA4\x94 \xF0\x9F\xA4\x90 \xF0\x9F\xA4\xA8 \xF0\x9F\x98\x90 \xF0\x9F\x98\x91 \xF0\x9F\x98\xB6 \xF0\x9F\x98\x8F \xF0\x9F\x98\x92 \xF0\x9F\x99\x84 \xF0\x9F\x98\xAC \xF0\x9F\x98\x8C \xF0\x9F\x98\x94 \xF0\x9F\x98\xAA \xF0\x9F\xA4\xA4 \xF0\x9F\x98\xB4 \xF0\x9F\x98\xB7 \xF0\x9F\xA4\x92 \xF0\x9F\xA4\x95 \xF0\x9F\xA4\xA2 \xF0\x9F\xA4\xAE \xF0\x9F\xA5\xB5 \xF0\x9F\xA5\xB6 \xF0\x9F\xA5\xB4 \xF0\x9F\x98\xB5 \xF0\x9F\xA4\xAF \xF0\x9F\xA4\xA0 \xF0\x9F\xA5\xB3 \xF0\x9F\x98\x8E \xF0\x9F\xA4\x93 \xF0\x9F\xA7\x90 \xF0\x9F\x98\x95 \xF0\x9F\x98\x9F \xF0\x9F\x99\x81 \xF0\x9F\x98\xAE \xF0\x9F\x98\xAF \xF0\x9F\x98\xB2 \xF0\x9F\x98\xB3 \xF0\x9F\xA5\xBA \xF0\x9F\x98\xA6 \xF0\x9F\x98\xA7 \xF0\x9F\x98\xA8 \xF0\x9F\x98\xB0 \xF0\x9F\x98\xA5 \xF0\x9F\x98\xA2 \xF0\x9F\x98\xAD \xF0\x9F\x98\xB1 \xF0\x9F\x98\x96 \xF0\x9F\x98\xA3 \xF0\x9F\x98\x9E \xF0\x9F\x98\x93 \xF0\x9F\x98\xA9 \xF0\x9F\x98\xAB \xF0\x9F\xA5\xB1 \xF0\x9F\x98\xA4 \xF0\x9F\x98\xA1 \xF0\x9F\x98\xA0 \xF0\x9F\xA4\xAC \xF0\x9F\x98\x88 \xF0\x9F\x91\xBF \xF0\x9F\x92\x80 \xF0\x9F\x92\xA9 \xF0\x9F\xA4\xA1 \xF0\x9F\x91\xBB \xF0\x9F\x91\xBD \xF0\x9F\xA4\x96",
    "\xF0\x9F\x91\x8B \xF0\x9F\xA4\x9A \xF0\x9F\x96\x90 \xE2\x9C\x8B \xF0\x9F\x96\x96 \xF0\x9F\x91\x8C \xF0\x9F\xA4\x8C \xF0\x9F\xA4\x8F \xE2\x9C\x8C \xF0\x9F\xA4\x9E \xF0\x9F\xA4\x9F \xF0\x9F\xA4\x98 \xF0\x9F\xA4\x99 \xF0\x9F\x91\x88 \xF0\x9F\x91\x89 \xF0\x9F\x91\x86 \xF0\x9F\x91\x87 \xE2\x98\x9D \xF0\x9F\x91\x8D \xF0\x9F\x91\x8E \xE2\x9C\x8A \xF0\x9F\x91\x8A \xF0\x9F\xA4\x9B \xF0\x9F\xA4\x9C \xF0\x9F\x91\x8F \xF0\x9F\x99\x8C \xF0\x9F\x91\x90 \xF0\x9F\xA4\xB2 \xF0\x9F\xA4\x9D \xF0\x9F\x99\x8F \xF0\x9F\x92\xAA \xF0\x9F\xA6\xBE \xF0\x9F\x91\x80 \xF0\x9F\x91\x81 \xF0\x9F\x91\x85 \xF0\x9F\x91\x84 \xF0\x9F\xA7\xA0 \xF0\x9F\x91\xB6 \xF0\x9F\xA7\x92 \xF0\x9F\x91\xA6 \xF0\x9F\x91\xA7 \xF0\x9F\xA7\x91 \xF0\x9F\x91\xA8 \xF0\x9F\x91\xA9 \xF0\x9F\xA7\x93 \xF0\x9F\x91\xB4 \xF0\x9F\x91\xB5 \xF0\x9F\x99\x8B \xF0\x9F\x99\x85 \xF0\x9F\x99\x86 \xF0\x9F\xA4\xB7 \xF0\x9F\xA4\xA6 \xF0\x9F\x92\x83 \xF0\x9F\x95\xBA \xF0\x9F\x9A\xB6 \xF0\x9F\x8F\x83",
    "\xE2\x9D\xA4 \xF0\x9F\xA7\xA1 \xF0\x9F\x92\x9B \xF0\x9F\x92\x9A \xF0\x9F\x92\x99 \xF0\x9F\x92\x9C \xF0\x9F\xA4\x8E \xF0\x9F\x96\xA4 \xF0\x9F\xA4\x8D \xF0\x9F\x92\x94 \xE2\x9D\xA3 \xF0\x9F\x92\x95 \xF0\x9F\x92\x9E \xF0\x9F\x92\x93 \xF0\x9F\x92\x97 \xF0\x9F\x92\x96 \xF0\x9F\x92\x98 \xF0\x9F\x92\x9D \xF0\x9F\x92\x9F \xF0\x9F\x92\x8B \xF0\x9F\x92\xAF \xF0\x9F\x92\xA2 \xF0\x9F\x92\xA5 \xF0\x9F\x92\xAB \xF0\x9F\x92\xA6 \xF0\x9F\x92\xA8 \xF0\x9F\x92\xAC \xF0\x9F\x92\xAD \xF0\x9F\x92\xA4 \xF0\x9F\x94\xA5 \xE2\x9C\xA8 \xE2\xAD\x90 \xF0\x9F\x8C\x9F \xE2\x9A\xA1 \xF0\x9F\x8E\x89 \xF0\x9F\x8E\x8A",
    "\xF0\x9F\x90\xB6 \xF0\x9F\x90\xB1 \xF0\x9F\x90\xAD \xF0\x9F\x90\xB9 \xF0\x9F\x90\xB0 \xF0\x9F\xA6\x8A \xF0\x9F\x90\xBB \xF0\x9F\x90\xBC \xF0\x9F\x90\xA8 \xF0\x9F\x90\xAF \xF0\x9F\xA6\x81 \xF0\x9F\x90\xAE \xF0\x9F\x90\xB7 \xF0\x9F\x90\xB8 \xF0\x9F\x90\xB5 \xF0\x9F\x99\x88 \xF0\x9F\x99\x89 \xF0\x9F\x99\x8A \xF0\x9F\x90\x94 \xF0\x9F\x90\xA7 \xF0\x9F\x90\xA6 \xF0\x9F\x90\xA4 \xF0\x9F\xA6\x86 \xF0\x9F\xA6\x85 \xF0\x9F\xA6\x89 \xF0\x9F\x90\xBA \xF0\x9F\x90\x97 \xF0\x9F\x90\xB4 \xF0\x9F\xA6\x84 \xF0\x9F\x90\x9D \xF0\x9F\x90\x9B \xF0\x9F\xA6\x8B \xF0\x9F\x90\x8C \xF0\x9F\x90\x9E \xF0\x9F\x90\xA2 \xF0\x9F\x90\x8D \xF0\x9F\x90\x99 \xF0\x9F\xA6\x80 \xF0\x9F\x90\xA0 \xF0\x9F\x90\xAC \xF0\x9F\x90\xB3 \xF0\x9F\x8C\xB5 \xF0\x9F\x8C\xB2 \xF0\x9F\x8C\xB3 \xF0\x9F\x8C\xB4 \xF0\x9F\x8C\xB1 \xF0\x9F\x8C\xBF \xF0\x9F\x8D\x80 \xF0\x9F\x8D\x81 \xF0\x9F\x8D\x82 \xF0\x9F\x8C\xB7 \xF0\x9F\x8C\xB9 \xF0\x9F\x8C\xBA \xF0\x9F\x8C\xB8 \xF0\x9F\x8C\xBC \xF0\x9F\x8C\xBB \xF0\x9F\x8C\x9E \xF0\x9F\x8C\x9D \xF0\x9F\x8C\x9A \xF0\x9F\x8C\x99 \xF0\x9F\x8C\x88 \xE2\x98\x81 \xE2\x9B\x84 \xE2\x9D\x84 \xF0\x9F\x8C\x8A",
    "\xF0\x9F\x8D\x8F \xF0\x9F\x8D\x8E \xF0\x9F\x8D\x90 \xF0\x9F\x8D\x8A \xF0\x9F\x8D\x8B \xF0\x9F\x8D\x8C \xF0\x9F\x8D\x89 \xF0\x9F\x8D\x87 \xF0\x9F\x8D\x93 \xF0\x9F\x8D\x92 \xF0\x9F\x8D\x91 \xF0\x9F\xA5\xAD \xF0\x9F\x8D\x8D \xF0\x9F\xA5\xA5 \xF0\x9F\xA5\x9D \xF0\x9F\x8D\x85 \xF0\x9F\xA5\x91 \xF0\x9F\xA5\xA6 \xF0\x9F\x8C\xB6 \xF0\x9F\x8C\xBD \xF0\x9F\xA5\x95 \xF0\x9F\xA5\x94 \xF0\x9F\xA5\x90 \xF0\x9F\x8D\x9E \xF0\x9F\xA7\x80 \xF0\x9F\xA5\x9A \xF0\x9F\x8D\xB3 \xF0\x9F\xA5\x93 \xF0\x9F\x8D\x94 \xF0\x9F\x8D\x9F \xF0\x9F\x8D\x95 \xF0\x9F\x8C\xAD \xF0\x9F\xA5\xAA \xF0\x9F\x8C\xAE \xF0\x9F\x8C\xAF \xF0\x9F\x8D\x9C \xF0\x9F\x8D\x9D \xF0\x9F\x8D\xA3 \xF0\x9F\x8D\xB1 \xF0\x9F\x8D\xA9 \xF0\x9F\x8D\xAA \xF0\x9F\x8E\x82 \xF0\x9F\x8D\xB0 \xF0\x9F\x8D\xAB \xF0\x9F\x8D\xAC \xF0\x9F\x8D\xAD \xF0\x9F\x8D\xA6 \xE2\x98\x95 \xF0\x9F\x8D\xB5 \xF0\x9F\x8D\xBA \xF0\x9F\x8D\xBB \xF0\x9F\x8D\xB7 \xF0\x9F\xA5\x82 \xF0\x9F\x8D\xB8 \xF0\x9F\x8D\xB9 \xF0\x9F\xA5\xA4",
    "\xE2\x9A\xBD \xF0\x9F\x8F\x80 \xF0\x9F\x8F\x88 \xE2\x9A\xBE \xF0\x9F\x8E\xBE \xF0\x9F\x8F\x90 \xF0\x9F\x8F\x89 \xF0\x9F\x8E\xB1 \xF0\x9F\x8F\x93 \xF0\x9F\x8F\xB8 \xF0\x9F\xA5\x8A \xF0\x9F\xA5\x8B \xE2\x9B\xB3 \xF0\x9F\x8E\xA3 \xF0\x9F\x8E\xBF \xF0\x9F\x8F\x82 \xF0\x9F\x8F\x8B \xF0\x9F\x9A\xB4 \xF0\x9F\x8F\x86 \xF0\x9F\xA5\x87 \xF0\x9F\xA5\x88 \xF0\x9F\xA5\x89 \xF0\x9F\x8E\xAE \xF0\x9F\x95\xB9 \xF0\x9F\x8E\xB2 \xF0\x9F\xA7\xA9 \xE2\x99\x9F \xF0\x9F\x8E\xAF \xF0\x9F\x8E\xB3 \xF0\x9F\x8E\xB8 \xF0\x9F\x8E\xB9 \xF0\x9F\x8E\xBA \xF0\x9F\x8E\xBB \xF0\x9F\xA5\x81 \xF0\x9F\x8E\xA4 \xF0\x9F\x8E\xA7 \xF0\x9F\x8E\xAC \xF0\x9F\x8E\xA8 \xF0\x9F\x8E\xAD \xF0\x9F\x8E\xAA",
    "\xF0\x9F\x9A\x97 \xF0\x9F\x9A\x95 \xF0\x9F\x9A\x99 \xF0\x9F\x9A\x8C \xF0\x9F\x8F\x8E \xF0\x9F\x9A\x93 \xF0\x9F\x9A\x91 \xF0\x9F\x9A\x92 \xF0\x9F\x9A\x9A \xF0\x9F\x9A\x9C \xF0\x9F\x9B\xB5 \xF0\x9F\x8F\x8D \xF0\x9F\x9A\xB2 \xF0\x9F\x9B\xB4 \xF0\x9F\x9A\x82 \xF0\x9F\x9A\x86 \xF0\x9F\x9A\x87 \xF0\x9F\x9A\x8A \xE2\x9C\x88 \xF0\x9F\x9B\xAB \xF0\x9F\x9B\xAC \xF0\x9F\x9A\x80 \xF0\x9F\x9B\xB8 \xF0\x9F\x9A\x81 \xE2\x9B\xB5 \xF0\x9F\x9A\xA4 \xF0\x9F\x9A\xA2 \xE2\x9A\x93 \xF0\x9F\x97\xBA \xF0\x9F\x97\xBD \xF0\x9F\x97\xBC \xF0\x9F\x8F\xB0 \xF0\x9F\x8F\xAF \xF0\x9F\x8F\x9F \xF0\x9F\x8E\xA1 \xF0\x9F\x8E\xA2 \xF0\x9F\x8F\x96 \xF0\x9F\x8F\x9D \xF0\x9F\x8F\x9C \xF0\x9F\x8C\x8B \xE2\x9B\xB0 \xF0\x9F\x8F\x94 \xF0\x9F\x8F\x95 \xF0\x9F\x8F\xA0 \xF0\x9F\x8F\xA1 \xF0\x9F\x8F\xA2 \xF0\x9F\x8F\xA5 \xF0\x9F\x8F\xA6 \xF0\x9F\x8F\xA8 \xF0\x9F\x8F\xAA \xF0\x9F\x8F\xAB \xE2\x9B\xAA \xF0\x9F\x8C\x83 \xF0\x9F\x8C\x86 \xF0\x9F\x8C\x89",
    "\xE2\x8C\x9A \xF0\x9F\x93\xB1 \xF0\x9F\x92\xBB \xE2\x8C\xA8 \xF0\x9F\x96\xA5 \xF0\x9F\x96\xA8 \xF0\x9F\x96\xB1 \xF0\x9F\x92\xBE \xF0\x9F\x92\xBF \xF0\x9F\x93\xB7 \xF0\x9F\x93\xB9 \xF0\x9F\x8E\xA5 \xF0\x9F\x93\xBA \xF0\x9F\x93\xBB \xF0\x9F\x8E\x99 \xE2\x8F\xB0 \xE2\x8C\x9B \xF0\x9F\x93\xA1 \xF0\x9F\x94\x8B \xF0\x9F\x94\x8C \xF0\x9F\x92\xA1 \xF0\x9F\x94\xA6 \xF0\x9F\x95\xAF \xF0\x9F\x92\xB8 \xF0\x9F\x92\xB5 \xF0\x9F\x92\xB0 \xF0\x9F\x92\xB3 \xF0\x9F\x92\x8E \xF0\x9F\x94\xA7 \xF0\x9F\x94\xA8 \xF0\x9F\x9B\xA0 \xE2\x9A\x99 \xF0\x9F\x94\xA9 \xF0\x9F\xA7\xB2 \xF0\x9F\x94\xAB \xF0\x9F\x92\xA3 \xF0\x9F\x94\xAA \xF0\x9F\x9B\xA1 \xF0\x9F\x94\xAE \xF0\x9F\x92\x8A \xF0\x9F\x92\x89 \xF0\x9F\xA7\xAA \xF0\x9F\x8C\xA1 \xF0\x9F\xA7\xB9 \xF0\x9F\xA7\xBB \xF0\x9F\x9B\x81 \xF0\x9F\x94\x91 \xF0\x9F\x97\x9D \xF0\x9F\x9A\xAA \xF0\x9F\x9B\x8B \xF0\x9F\x9B\x8F \xF0\x9F\xA7\xB8 \xF0\x9F\x8E\x81 \xF0\x9F\x8E\x88 \xE2\x9C\x89 \xF0\x9F\x93\xA6 \xF0\x9F\x93\xAB \xF0\x9F\x93\x9D \xF0\x9F\x93\x81 \xF0\x9F\x93\x85 \xF0\x9F\x93\x8C \xF0\x9F\x93\x8E \xE2\x9C\x82 \xF0\x9F\x94\x92 \xF0\x9F\x94\x93",
    "\xE2\x9C\x85 \xE2\x98\x91 \xE2\x9C\x94 \xE2\x9D\x8C \xE2\x9D\x8E \xE2\x9E\x95 \xE2\x9E\x96 \xE2\x9E\x97 \xE2\x9C\x96 \xE2\x9D\x93 \xE2\x9D\x94 \xE2\x9D\x95 \xE2\x9D\x97 \xE2\x9A\xA0 \xF0\x9F\x9A\xAB \xE2\x9B\x94 \xF0\x9F\x94\x9E \xF0\x9F\x93\xB5 \xE2\x99\xBB \xF0\x9F\x94\xB0 \xE2\xAD\x95 \xF0\x9F\x86\x97 \xF0\x9F\x86\x95 \xF0\x9F\x86\x92 \xF0\x9F\x86\x93 \xF0\x9F\x86\x99 \xF0\x9F\x94\x9D \xF0\x9F\x94\x9C \xF0\x9F\x94\x99 \xE2\x96\xB6 \xE2\x8F\xB8 \xE2\x8F\xB9 \xE2\x8F\xBA \xE2\x8F\xAD \xE2\x8F\xAE \xE2\x8F\xA9 \xE2\x8F\xAA \xF0\x9F\x94\x80 \xF0\x9F\x94\x81 \xF0\x9F\x94\x82 \xE2\xAC\x86 \xE2\xAC\x87 \xE2\xAC\x85 \xE2\x9E\xA1 \xE2\x86\x97 \xE2\x86\x98 \xE2\x86\x99 \xE2\x86\x96 \xE2\x86\x95 \xE2\x86\x94 \xF0\x9F\x94\x83 \xF0\x9F\x8E\xB5 \xF0\x9F\x8E\xB6 \xE2\x84\xA2 \xC2\xA9 \xC2\xAE \xF0\x9F\x94\xB4 \xF0\x9F\x9F\xA0 \xF0\x9F\x9F\xA1 \xF0\x9F\x9F\xA2 \xF0\x9F\x94\xB5 \xF0\x9F\x9F\xA3 \xE2\x9A\xAB \xE2\x9A\xAA \xF0\x9F\x9F\xA5 \xF0\x9F\x9F\xA7 \xF0\x9F\x9F\xA8 \xF0\x9F\x9F\xA9 \xF0\x9F\x9F\xA6 \xF0\x9F\x9F\xAA \xE2\xAC\x9B \xE2\xAC\x9C"
};

static void picker_load(App *app);
static void picker_reset_items(App *app);
static void picker_request(App *app, const char *kind, const char *body);
static bool parse_sticker(PickerItem *item, const JsonValue *sticker);
static bool parse_animation(PickerItem *item, const JsonValue *animation);
static void send_picker_item(App *app, const PickerItem *item);
static void remember_emoji(App *app, const char *emoji);
static void insert_emoji(App *app, const char *emoji);
static void picker_reveal(App *app);
static void run_gif_search(App *app);
static void install_linked_pack(App *app);
static size_t linked_pack_slot(const App *app);
static char *reply_field(const App *app);

size_t emoji_category_count(void)
{
    return sizeof(emoji_category_names) / sizeof(emoji_category_names[0]);
}

size_t emoji_in_category(size_t category, const char **out, size_t capacity)
{
    if (category >= emoji_category_count()) return 0U;
    static char storage[sizeof(emoji_category_lists) / sizeof(emoji_category_lists[0])][1600];
    static bool split[sizeof(emoji_category_lists) / sizeof(emoji_category_lists[0])];
    char *list = storage[category];
    if (!split[category]) {
        copy_text(list, sizeof(storage[0]), emoji_category_lists[category]);
        for (char *p = list; *p != '\0'; ++p) if (*p == ' ') *p = '\0';
        split[category] = true;
    }
    const char *end = list + strlen(emoji_category_lists[category]);
    size_t count = 0U;
    for (const char *p = list; p < end && count < capacity; p += strlen(p) + 1U)
        if (*p != '\0') out[count++] = p;
    return count;
}

size_t picker_strip_count(const App *app)
{
    if (app->picker_tab == PICKER_EMOJI) return emoji_category_count() + 1U;
    if (app->picker_tab == PICKER_STICKERS) return app->sticker_pack_count + 1U;
    return 2U;
}

const char *picker_strip_label(const App *app, size_t index, char *out, size_t capacity)
{
    if (index == 0U) copy_text(out, capacity, app->picker_tab == PICKER_GIFS ? "SAVED" : "RECENT");
    else if (app->picker_tab == PICKER_EMOJI) copy_text(out, capacity, emoji_category_names[index - 1U]);
    else if (app->picker_tab == PICKER_STICKERS && index - 1U < app->sticker_pack_count) {
        const StickerPack *pack = &app->sticker_packs[index - 1U];
        char upper[80];
        upper_copy(upper, sizeof(upper), pack->title);
        if (pack->installed) copy_text(out, capacity, upper);
        else snprintf(out, capacity, "+ ADD %s", upper);
    } else copy_text(out, capacity, app->gif_query);
    return out;
}

static void picker_reset_items(App *app)
{
    app->picker_item_count = 0U;
    app->picker_index = 0U;
    app->picker_scroll = 0U;
    app->picker_loading = false;
    ++app->picker_generation;
}

static void picker_request(App *app, const char *kind, const char *body)
{
    char request[1400];
    const size_t length = strlen(body);
    if (length < 2U || length + 64U >= sizeof(request)) return;
    snprintf(request, sizeof(request), "%.*s,\"@extra\":\"picker:%lld:%s\"}", (int)(length - 1U), body,
             (long long)app->picker_generation, kind);
    send_request(app, request);
}

static void picker_load(App *app)
{
    picker_reset_items(app);
    char body[600];
    if (app->picker_tab == PICKER_EMOJI) {
        if (app->picker_strip == 0U) {
            for (size_t i = 0U; i < app->recent_emoji_count; ++i) {
                PickerItem *item = &app->picker_items[app->picker_item_count++];
                memset(item, 0, sizeof(*item));
                copy_text(item->emoji, sizeof(item->emoji), app->recent_emoji[i]);
            }
            return;
        }
        const char *list[MAX_PICKER_ITEMS];
        const size_t count = emoji_in_category(app->picker_strip - 1U, list, MAX_PICKER_ITEMS);
        for (size_t i = 0U; i < count; ++i) {
            PickerItem *item = &app->picker_items[app->picker_item_count++];
            memset(item, 0, sizeof(*item));
            copy_text(item->emoji, sizeof(item->emoji), list[i]);
        }
        return;
    }
    app->picker_loading = true;
    if (app->picker_tab == PICKER_STICKERS) {
        if (app->picker_strip == 0U) {
            picker_request(app, "recent", "{\"@type\":\"getRecentStickers\",\"is_attached\":false}");
            picker_request(app, "sets", "{\"@type\":\"getInstalledStickerSets\",\"sticker_type\":{\"@type\":\"stickerTypeRegular\"}}");
        } else if (app->picker_strip - 1U < app->sticker_pack_count) {
            snprintf(body, sizeof(body), "{\"@type\":\"getStickerSet\",\"set_id\":%lld}",
                     (long long)app->sticker_packs[app->picker_strip - 1U].id);
            picker_request(app, "set", body);
        }
        return;
    }
    if (app->picker_strip == 0U) picker_request(app, "saved", "{\"@type\":\"getSavedAnimations\"}");
    else if (app->gif_query[0] != '\0') run_gif_search(app);
    else app->picker_loading = false;
}

static void run_gif_search(App *app)
{
    picker_reset_items(app);
    app->picker_loading = true;
    if (app->gif_bot_id == 0) {
        picker_request(app, "bot", "{\"@type\":\"searchPublicChat\",\"username\":\"gif\"}");
        return;
    }
    char *query = quote_json_text(app->gif_query);
    if (query == NULL) return;
    char body[600];
    snprintf(body, sizeof(body),
             "{\"@type\":\"getInlineQueryResults\",\"bot_user_id\":%lld,\"chat_id\":%lld,\"user_location\":null,\"query\":%s,\"offset\":\"\"}",
             (long long)app->gif_bot_id, (long long)app->active_chat_id, query);
    free(query);
    picker_request(app, "query", body);
}

void open_picker(App *app, int tab)
{
    if (app->active_chat_id == 0) return;
    app->picker_open = true;
    app->picker_preview = false;
    app->gif_query_editing = false;
    app->picker_tab = SDL_clamp(tab, 0, PICKER_TABS - 1);
    app->picker_strip = app->picker_tab == PICKER_EMOJI && app->recent_emoji_count == 0U ? 1U : 0U;
    app->picker_row = 2;
    picker_load(app);
}

void close_picker(App *app)
{
    app->picker_open = false;
    app->picker_preview = false;
    app->gif_query_editing = false;
    ++app->picker_generation;
    save_recent_emoji(app);
}

void toggle_picker(App *app)
{
    if (app->picker_open) close_picker(app);
    else open_picker(app, app->picker_tab);
}

void picker_select_tab(App *app, int tab)
{
    if (tab < 0) tab = PICKER_TABS - 1;
    if (tab >= PICKER_TABS) tab = 0;
    app->picker_tab = tab;
    app->gif_query_editing = false;
    app->picker_strip = tab == PICKER_EMOJI && app->recent_emoji_count == 0U ? 1U : 0U;
    picker_load(app);
}

void picker_select_strip(App *app, size_t index)
{
    const size_t count = picker_strip_count(app);
    if (index >= count) return;
    if (app->picker_tab == PICKER_GIFS && index == 1U) {
        app->picker_strip = 1U;
        app->gif_query_editing = true;
        app->picker_row = 1;
        return;
    }
    app->gif_query_editing = false;
    if (index == app->picker_strip && app->picker_item_count > 0U) return;
    app->picker_strip = index;
    picker_load(app);
}

static void picker_reveal(App *app)
{
    const size_t columns = app->picker_columns > 0U ? app->picker_columns : 1U;
    const size_t rows = app->picker_rows > 0U ? app->picker_rows : 1U;
    const size_t row = app->picker_index / columns;
    if (row < app->picker_scroll) app->picker_scroll = row;
    else if (row >= app->picker_scroll + rows) app->picker_scroll = row - rows + 1U;
}

void picker_scroll_rows(App *app, int rows)
{
    const size_t columns = app->picker_columns > 0U ? app->picker_columns : 1U;
    const size_t total = (app->picker_item_count + columns - 1U) / columns;
    const size_t visible = app->picker_rows > 0U ? app->picker_rows : 1U;
    const size_t limit = total > visible ? total - visible : 0U;
    if (rows < 0) app->picker_scroll = app->picker_scroll > (size_t)(-rows) ? app->picker_scroll - (size_t)(-rows) : 0U;
    else app->picker_scroll = SDL_min(limit, app->picker_scroll + (size_t)rows);
}

static size_t linked_pack_slot(const App *app)
{
    if (app->picker_tab != PICKER_STICKERS || app->picker_strip == 0U) return SIZE_MAX;
    const size_t slot = app->picker_strip - 1U;
    return slot < app->sticker_pack_count && !app->sticker_packs[slot].installed ? slot : SIZE_MAX;
}

static void install_linked_pack(App *app)
{
    const size_t slot = linked_pack_slot(app);
    if (slot == SIZE_MAX) return;
    char body[200];
    snprintf(body, sizeof(body), "{\"@type\":\"changeStickerSet\",\"set_id\":%lld,\"is_installed\":true,\"is_archived\":false}",
             (long long)app->sticker_packs[slot].id);
    picker_request(app, "install", body);
    app->sticker_packs[slot].installed = true;
    snprintf(app->status, sizeof(app->status), "Added sticker pack %s.", app->sticker_packs[slot].title);
}

void picker_text(App *app, const char *text)
{
    if (!app->gif_query_editing) return;
    const size_t used = strlen(app->gif_query);
    const size_t incoming = strlen(text);
    if (used + incoming >= sizeof(app->gif_query)) return;
    memcpy(app->gif_query + used, text, incoming + 1U);
}

void picker_key(App *app, SDL_Keycode key)
{
    const size_t columns = app->picker_columns > 0U ? app->picker_columns : 1U;
    if (app->picker_preview) {
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) picker_activate(app, app->picker_index);
        else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) app->picker_preview = false;
        return;
    }
    if (app->gif_query_editing) {
        if (key == SDLK_ESCAPE) app->gif_query_editing = false;
        else if (key == SDLK_BACKSPACE) {
            size_t length = strlen(app->gif_query);
            while (length > 0U && ((unsigned char)app->gif_query[length - 1U] & 0xC0U) == 0x80U) --length;
            if (length > 0U) app->gif_query[length - 1U] = '\0';
        } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
            app->gif_query_editing = false;
            app->picker_strip = 1U;
            if (app->gif_query[0] != '\0') {
                run_gif_search(app);
                app->picker_row = 2;
            }
        } else if (key == SDLK_DOWN) {
            app->gif_query_editing = false;
            app->picker_row = 2;
        }
        return;
    }
    if (key == SDLK_ESCAPE) { close_picker(app); return; }
    if (key == SDLK_TAB) { picker_select_tab(app, app->picker_tab + 1); return; }
    const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER;
    if (app->picker_row == 0) {
        if (key == SDLK_LEFT) picker_select_tab(app, app->picker_tab - 1);
        else if (key == SDLK_RIGHT) picker_select_tab(app, app->picker_tab + 1);
        else if (key == SDLK_DOWN || enter) app->picker_row = 1;
        return;
    }
    if (app->picker_row == 1) {
        const size_t count = picker_strip_count(app);
        if (key == SDLK_LEFT && app->picker_strip > 0U) picker_select_strip(app, app->picker_strip - 1U);
        else if (key == SDLK_RIGHT && app->picker_strip + 1U < count) {
            if (app->picker_tab == PICKER_GIFS) app->picker_strip = 1U;
            else picker_select_strip(app, app->picker_strip + 1U);
        } else if (key == SDLK_UP) app->picker_row = 0;
        else if (enter && linked_pack_slot(app) != SIZE_MAX) install_linked_pack(app);
        else if (enter && app->picker_tab == PICKER_GIFS && app->picker_strip == 1U) picker_select_strip(app, 1U);
        else if (key == SDLK_DOWN || enter) {
            if (app->picker_tab == PICKER_GIFS && app->picker_strip == 0U && app->picker_item_count == 0U) picker_load(app);
            app->picker_row = 2;
        }
        return;
    }
    if (key == SDLK_UP) {
        if (app->picker_index < columns) app->picker_row = 1;
        else app->picker_index -= columns;
    } else if (key == SDLK_DOWN) {
        if (app->picker_index + columns < app->picker_item_count) app->picker_index += columns;
        else if (app->picker_item_count > 0U && app->picker_index / columns < (app->picker_item_count - 1U) / columns)
            app->picker_index = app->picker_item_count - 1U;
    } else if (key == SDLK_LEFT && app->picker_index > 0U) --app->picker_index;
    else if (key == SDLK_RIGHT && app->picker_index + 1U < app->picker_item_count) ++app->picker_index;
    else if (key == SDLK_PAGEUP) {
        const size_t step = columns * SDL_max(1U, app->picker_rows);
        app->picker_index = app->picker_index > step ? app->picker_index - step : 0U;
    } else if (key == SDLK_PAGEDOWN && app->picker_item_count > 0U) {
        const size_t step = columns * SDL_max(1U, app->picker_rows);
        app->picker_index = SDL_min(app->picker_item_count - 1U, app->picker_index + step);
    } else if (enter) picker_activate(app, app->picker_index);
    picker_reveal(app);
}

static void insert_emoji(App *app, const char *emoji)
{
    const size_t used = strlen(app->input);
    const size_t incoming = strlen(emoji);
    if (used + incoming >= sizeof(app->input)) return;
    const size_t cursor = SDL_min(used, app->input_cursor);
    memmove(app->input + cursor + incoming, app->input + cursor, used - cursor + 1U);
    memcpy(app->input + cursor, emoji, incoming);
    app->input_cursor = cursor + incoming;
    remember_active_draft(app, false);
    remember_emoji(app, emoji);
}

static void remember_emoji(App *app, const char *emoji)
{
    size_t found = app->recent_emoji_count;
    for (size_t i = 0U; i < app->recent_emoji_count; ++i)
        if (strcmp(app->recent_emoji[i], emoji) == 0) { found = i; break; }
    if (found == app->recent_emoji_count && app->recent_emoji_count < MAX_RECENT_EMOJI) ++app->recent_emoji_count;
    if (found >= app->recent_emoji_count) found = app->recent_emoji_count - 1U;
    memmove(app->recent_emoji[1], app->recent_emoji[0], found * sizeof(app->recent_emoji[0]));
    copy_text(app->recent_emoji[0], sizeof(app->recent_emoji[0]), emoji);
    app->recent_emoji_dirty = true;
}

void picker_activate(App *app, size_t index)
{
    if (index >= app->picker_item_count) return;
    app->picker_index = index;
    const PickerItem item = app->picker_items[index];
    if (app->picker_tab == PICKER_EMOJI) {
        insert_emoji(app, item.emoji);
        return;
    }
    if (app->preview_before_send && !app->picker_preview) {
        app->picker_preview = true;
        return;
    }
    send_picker_item(app, &item);
    close_picker(app);
}

static char *reply_field(const App *app)
{
    char *field = malloc(200U);
    if (field == NULL) return NULL;
    if (app->replying_to_id != 0)
        snprintf(field, 200U, "\"reply_to\":{\"@type\":\"inputMessageReplyToMessage\",\"message_id\":%lld,\"quote\":null,\"checklist_task_id\":0},",
                 (long long)app->replying_to_id);
    else field[0] = '\0';
    return field;
}

static void send_picker_item(App *app, const PickerItem *item)
{
    char *reply = reply_field(app);
    if (reply == NULL) return;
    char request[1200];
    if (app->picker_tab == PICKER_GIFS && item->result_id[0] != '\0') {
        char *result = quote_json_text(item->result_id);
        if (result == NULL) { free(reply); return; }
        snprintf(request, sizeof(request),
                 "{\"@type\":\"sendInlineQueryResultMessage\",\"chat_id\":%lld,%s,%s\"options\":null,"
                 "\"query_id\":%lld,\"result_id\":%s,\"hide_via_bot\":false}",
                 (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id), reply, (long long)app->gif_query_id, result);
        free(result);
    } else if (app->picker_tab == PICKER_GIFS) {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,%s\"input_message_content\":{\"@type\":\"inputMessageAnimation\","
                 "\"animation\":{\"@type\":\"inputAnimation\",\"animation\":{\"@type\":\"inputFileId\",\"id\":%d},\"thumbnail\":null,"
                 "\"added_sticker_file_ids\":[],\"duration\":0,\"width\":%d,\"height\":%d},\"caption\":null,\"show_caption_above_media\":false,\"has_spoiler\":false}}",
                 (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id), reply, item->file_id, item->width, item->height);
    } else {
        char *emoji = quote_json_text(item->emoji);
        if (emoji == NULL) { free(reply); return; }
        snprintf(request, sizeof(request),
                 "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,%s\"input_message_content\":{\"@type\":\"inputMessageSticker\","
                 "\"sticker\":{\"@type\":\"inputSticker\",\"sticker\":{\"@type\":\"inputFileId\",\"id\":%d},\"thumbnail\":null,"
                 "\"width\":%d,\"height\":%d},\"emoji\":%s}}",
                 (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id), reply, item->file_id, item->width, item->height, emoji);
        free(emoji);
    }
    free(reply);
    send_request(app, request);
    app->replying_to_id = 0;
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
}

static bool usable_thumbnail(const JsonValue *thumbnail)
{
    const char *format = json_string(json_get(json_get(thumbnail, "format"), "@type"));
    return format != NULL && (strcmp(format, "thumbnailFormatJpeg") == 0 || strcmp(format, "thumbnailFormatPng") == 0 ||
                              strcmp(format, "thumbnailFormatWebp") == 0);
}

static bool parse_sticker(PickerItem *item, const JsonValue *sticker)
{
    memset(item, 0, sizeof(*item));
    item->file_id = (int)json_integer(json_get(json_get(sticker, "sticker"), "id"), 0);
    if (item->file_id == 0) return false;
    item->width = (int)json_integer(json_get(sticker, "width"), 512);
    item->height = (int)json_integer(json_get(sticker, "height"), 512);
    copy_text(item->emoji, sizeof(item->emoji), json_string(json_get(sticker, "emoji")));
    const char *format = json_string(json_get(json_get(sticker, "format"), "@type"));
    const JsonValue *thumbnail = json_get(sticker, "thumbnail");
    item->format = format == NULL ? 0 : strcmp(format, "stickerFormatTgs") == 0 ? STICKER_LOTTIE :
                   strcmp(format, "stickerFormatWebm") == 0 ? STICKER_VIDEO : STICKER_STATIC;
    if (format != NULL && strcmp(format, "stickerFormatWebp") == 0) item->preview_file_id = item->file_id;
    else if (usable_thumbnail(thumbnail)) item->preview_file_id = (int)json_integer(json_get(json_get(thumbnail, "file"), "id"), 0);
    return true;
}

static bool parse_animation(PickerItem *item, const JsonValue *animation)
{
    memset(item, 0, sizeof(*item));
    item->file_id = (int)json_integer(json_get(json_get(animation, "animation"), "id"), 0);
    if (item->file_id == 0) return false;
    item->size = json_integer(json_get(json_get(animation, "animation"), "size"), 0);
    if (item->size == 0) item->size = json_integer(json_get(json_get(animation, "animation"), "expected_size"), 0);
    item->width = (int)json_integer(json_get(animation, "width"), 0);
    item->height = (int)json_integer(json_get(animation, "height"), 0);
    const JsonValue *thumbnail = json_get(animation, "thumbnail");
    if (usable_thumbnail(thumbnail)) item->preview_file_id = (int)json_integer(json_get(json_get(thumbnail, "file"), "id"), 0);
    return true;
}

static void fill_stickers(App *app, const JsonValue *stickers)
{
    for (size_t i = 0U; i < json_count(stickers) && app->picker_item_count < MAX_PICKER_ITEMS; ++i)
        if (parse_sticker(&app->picker_items[app->picker_item_count], json_at(stickers, i))) ++app->picker_item_count;
}

static void add_pack(App *app, const JsonValue *set, bool installed)
{
    const int64_t id = json_integer(json_get(set, "id"), 0);
    if (id == 0) return;
    for (size_t i = 0U; i < app->sticker_pack_count; ++i) if (app->sticker_packs[i].id == id) return;
    if (app->sticker_pack_count >= MAX_STICKER_PACKS) return;
    StickerPack *pack = &app->sticker_packs[app->sticker_pack_count++];
    pack->id = id;
    pack->installed = installed;
    copy_text(pack->title, sizeof(pack->title), json_string(json_get(set, "title")));
    copy_text(pack->name, sizeof(pack->name), json_string(json_get(set, "name")));
}

bool picker_handle_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra == NULL || strncmp(extra, "picker:", 7U) != 0) return false;
    char *kind = NULL;
    const int64_t generation = strtoll(extra + 7, &kind, 10);
    if (kind == NULL || *kind != ':') return true;
    ++kind;
    if (strcmp(kind, "install") == 0) return true;
    if (strcmp(kind, "link") == 0 && strcmp(type, "stickerSet") == 0) {
        const int64_t id = json_integer(json_get(root, "id"), 0);
        size_t slot = SIZE_MAX;
        for (size_t i = 0U; i < app->sticker_pack_count; ++i) if (app->sticker_packs[i].id == id) slot = i;
        if (slot == SIZE_MAX) {
            const bool installed = json_true(json_get(root, "is_installed"));
            if (app->sticker_pack_count >= MAX_STICKER_PACKS) app->sticker_pack_count = MAX_STICKER_PACKS - 1U;
            memmove(&app->sticker_packs[1], &app->sticker_packs[0], app->sticker_pack_count * sizeof(app->sticker_packs[0]));
            ++app->sticker_pack_count;
            StickerPack *pack = &app->sticker_packs[0];
            pack->id = id;
            pack->installed = installed;
            copy_text(pack->title, sizeof(pack->title), json_string(json_get(root, "title")));
            copy_text(pack->name, sizeof(pack->name), json_string(json_get(root, "name")));
            slot = 0U;
        }
        open_picker(app, PICKER_STICKERS);
        app->picker_strip = slot + 1U;
        app->picker_row = 1;
        picker_reset_items(app);
        fill_stickers(app, json_get(root, "stickers"));
        return true;
    }
    if (strcmp(kind, "link") == 0) {
        notify_error(app, "That sticker pack isn't available.");
        return true;
    }
    if (generation != app->picker_generation || !app->picker_open) return true;
    if (strcmp(type, "error") == 0) {
        app->picker_loading = false;
        if (strcmp(kind, "bot") == 0 || strcmp(kind, "query") == 0)
            notify_error(app, "GIF search isn't available right now.");
        return true;
    }
    if (strcmp(kind, "sets") == 0) {
        const JsonValue *sets = json_get(root, "sets");
        for (size_t i = 0U; i < json_count(sets); ++i) add_pack(app, json_at(sets, i), true);
        return true;
    }
    if (strcmp(kind, "bot") == 0) {
        const JsonValue *chat_type = json_get(root, "type");
        app->gif_bot_id = json_integer(json_get(chat_type, "user_id"), 0);
        if (app->gif_bot_id != 0) run_gif_search(app);
        else app->picker_loading = false;
        return true;
    }
    app->picker_loading = false;
    if (strcmp(kind, "set") == 0 || strcmp(kind, "recent") == 0) {
        fill_stickers(app, json_get(root, "stickers"));
        return true;
    }
    if (strcmp(kind, "saved") == 0) {
        const JsonValue *animations = json_get(root, "animations");
        for (size_t i = 0U; i < json_count(animations) && app->picker_item_count < MAX_PICKER_ITEMS; ++i)
            if (parse_animation(&app->picker_items[app->picker_item_count], json_at(animations, i))) ++app->picker_item_count;
        return true;
    }
    if (strcmp(kind, "query") == 0) {
        app->gif_query_id = json_integer(json_get(root, "inline_query_id"), 0);
        const JsonValue *results = json_get(root, "results");
        for (size_t i = 0U; i < json_count(results) && app->picker_item_count < MAX_PICKER_ITEMS; ++i) {
            const JsonValue *result = json_at(results, i);
            const char *result_type = json_string(json_get(result, "@type"));
            if (result_type == NULL || strcmp(result_type, "inlineQueryResultAnimation") != 0) continue;
            PickerItem *item = &app->picker_items[app->picker_item_count];
            if (!parse_animation(item, json_get(result, "animation"))) continue;
            copy_text(item->result_id, sizeof(item->result_id), json_string(json_get(result, "id")));
            ++app->picker_item_count;
        }
        return true;
    }
    return true;
}

void open_sticker_set_link(App *app, const char *name)
{
    if (name == NULL || name[0] == '\0' || app->active_chat_id == 0) {
        copy_text(app->status, sizeof(app->status), "Open a chat first to use this sticker pack.");
        return;
    }
    char *quoted = quote_json_text(name);
    if (quoted == NULL) return;
    char body[300];
    snprintf(body, sizeof(body), "{\"@type\":\"searchStickerSet\",\"name\":%s,\"ignore_cache\":false}", quoted);
    free(quoted);
    picker_request(app, "link", body);
}

void open_sticker_set_id(App *app, int64_t set_id)
{
    if (set_id == 0 || app->active_chat_id == 0) return;
    char body[160];
    snprintf(body, sizeof(body), "{\"@type\":\"getStickerSet\",\"set_id\":%lld}", (long long)set_id);
    picker_request(app, "link", body);
}

void note_typing(App *app)
{
    if (app->active_chat_id == 0 || app->input[0] == '\0') return;
    const uint64_t now = SDL_GetTicks();
    if (app->typing_chat_id == app->active_chat_id && now - app->typing_tick < 4500U) return;
    char request[300];
    snprintf(request, sizeof(request),
             "{\"@type\":\"sendChatAction\",\"chat_id\":%lld,%s,\"business_connection_id\":\"\","
             "\"action\":{\"@type\":\"chatActionTyping\"}}", (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id));
    send_request(app, request);
    app->typing_chat_id = app->active_chat_id;
    app->typing_tick = now;
}

void stop_typing(App *app, bool send_cancel)
{
    if (app->typing_chat_id == 0) return;
    if (send_cancel) {
        char request[300];
        snprintf(request, sizeof(request),
                 "{\"@type\":\"sendChatAction\",\"chat_id\":%lld,\"topic_id\":null,\"business_connection_id\":\"\","
                 "\"action\":{\"@type\":\"chatActionCancel\"}}", (long long)app->typing_chat_id);
        send_request(app, request);
    }
    app->typing_chat_id = 0;
}

void load_recent_emoji(App *app)
{
    if (app->emoji_path[0] == '\0') return;
    FILE *file = fopen(app->emoji_path, "rb");
    if (file == NULL) return;
    char line[64];
    app->recent_emoji_count = 0U;
    while (app->recent_emoji_count < MAX_RECENT_EMOJI && fgets(line, sizeof(line), file) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0' || strlen(line) >= sizeof(app->recent_emoji[0])) continue;
        copy_text(app->recent_emoji[app->recent_emoji_count++], sizeof(app->recent_emoji[0]), line);
    }
    fclose(file);
}

void save_recent_emoji(App *app)
{
    if (!app->recent_emoji_dirty || app->emoji_path[0] == '\0') return;
    FILE *file = fopen(app->emoji_path, "wb");
    if (file == NULL) return;
    for (size_t i = 0U; i < app->recent_emoji_count; ++i) fprintf(file, "%s\n", app->recent_emoji[i]);
    fclose(file);
    app->recent_emoji_dirty = false;
}
