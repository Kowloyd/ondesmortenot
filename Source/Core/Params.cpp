#include "Params.h"

namespace ondes
{
namespace
{
constexpr int choiceCount (const char* s)
{
    int n = 1;
    for (; *s != 0; ++s) if (*s == '|') ++n;
    return n;
}

const ParamInfo table[] = {
#define F(id, name, mn, mx, df, centre, unit) { #id, name, ParamKind::Float, float (mn), float (mx), float (df), float (centre), unit },
#define C(id, name, items, df) { #id, name, ParamKind::Choice, 0.0f, float (choiceCount (items) - 1), float (df), 0.0f, items },
#define B(id, name, df) { #id, name, ParamKind::Bool, 0.0f, 1.0f, float (df), 0.0f, "" },
#define I(id, name, mn, mx, df) { #id, name, ParamKind::Int, float (mn), float (mx), float (df), 0.0f, "" },
#include "Params.def"
#undef F
#undef C
#undef B
#undef I
};
static_assert (sizeof (table) / sizeof (table[0]) == P::count);
}

const ParamInfo& paramInfo (int i) noexcept { return table[i]; }

int findParam (std::string_view id) noexcept
{
    for (int i = 0; i < P::count; ++i)
        if (id == table[i].id) return i;
    return -1;
}

bool isPresetParam (int i) noexcept
{
    return ! ((i >= P::midiMode && i <= P::rbFromMW) || i == P::masterTune
              || i == P::rbPos || i == P::rbTouch);
}
}
