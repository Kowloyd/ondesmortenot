#pragma once
#include <string_view>

namespace ondes
{
/** Parameter indices, generated from Params.def. */
namespace P
{
enum Id : int
{
#define F(id, ...) id,
#define C(id, ...) id,
#define B(id, ...) id,
#define I(id, ...) id,
#include "Params.def"
#undef F
#undef C
#undef B
#undef I
    count
};
}

enum class ParamKind { Float, Choice, Bool, Int };

struct ParamInfo
{
    const char* id;
    const char* name;
    ParamKind kind;
    float min, max, def, centre;
    const char* text; // unit for floats, "a|b|c" for choices
};

const ParamInfo& paramInfo (int index) noexcept;
int findParam (std::string_view id) noexcept; // -1 when unknown

/** Controller set-up and performance state stay put when a preset is loaded. */
bool isPresetParam (int index) noexcept;
}
