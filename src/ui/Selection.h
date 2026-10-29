#pragma once

#include "Layout.h"

namespace Gibson
{
    // The entry an arrow key moves the selection to from `selected`, or -1.
    // `dx`/`dz` is the direction (-1, 0 or 1; up the screen is -z). On a grid
    // it steps a cell or a row; among placed objects it takes the nearest one
    // that way, favoring straight lines. With nothing selected it starts at 0.
    int NextSelection(const Layout& layout, int selected, int dx, int dz);
}
