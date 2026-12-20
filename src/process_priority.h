// The game's priority on Windows: a step above other programs while its
// window has the focus, as theirs otherwise (src/process_priority.cpp).
#pragma once

namespace rg::priority
{

// Called by the presenting thread at each pass of its loop, with whether the
// window has the keyboard focus now; acts only when that changes. Does
// nothing on other systems, or with RG_PRIORITY=normal; RG_PRIORITY=above
// keeps the step above with the window out of focus or hidden.
void update(bool focused);

} // namespace rg::priority
