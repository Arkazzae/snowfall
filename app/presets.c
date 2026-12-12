/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "instrument.h"

const char *groove_factory_name(unsigned index)
{
    extern const char *snow_factory(unsigned);
    return snow_factory(index);
}
int groove_factory_build(unsigned index, struct groove_project *p)
{
    /* The panel loads Snowfall scenes directly, not stock file recipes. */
    (void)index; (void)p;
    return GROOVE_PROJECT_INVALID;
}
