// The saved brew recipes: brew codes (see recipe.h), kept in flash.
// Starts with two examples; added and removed through the console (console.h).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "recipe.h"

static constexpr int MAX_RECIPES = 12;
static constexpr int RECIPE_CODE_MAX = 160;   // bytes in one brew code, plus the terminator

void recipesLoad();                    // from flash, or the examples the first time
int recipesCount();
const char* recipeCode(int i);
bool recipeGet(int i, Recipe* out);    // parsed; false if i is out of range
uint32_t recipesVersion();             // changes whenever the list does

// Both return false and fill err with the reason (e.g. the parser's message)
bool recipesAdd(const char* code, char* err, size_t errLen);
bool recipesSet(int i, const char* code, char* err, size_t errLen);   // replace recipe i in place
bool recipesDelete(int i, char* err, size_t errLen);
void recipesReset();                   // back to the examples
