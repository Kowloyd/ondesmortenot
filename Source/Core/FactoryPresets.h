#pragma once
#include "Params.h"

namespace ondes
{
constexpr int kNumFactoryPresets = 200;
constexpr int kNumCategories = 8;
const char* categoryName (int category) noexcept;

struct FactoryPreset { const char* name; int category; const char* recipe; };
const FactoryPreset& factoryPreset (int index) noexcept;

/** Writes a complete set of real-world parameter values (P::count floats). Returns false on a malformed recipe. */
bool loadFactoryPreset (int index, float* values, bool applyTrim = true);
}
