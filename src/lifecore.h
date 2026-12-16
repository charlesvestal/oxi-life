/* The shared plinky-life headers, in the order they depend on each other.

   They are header-only C with no Plinky API, used here unchanged. Include this
   rather than any of them directly. */
#ifndef LIFECORE_H
#define LIFECORE_H

#include <stdint.h>

#include "life.h"
#include "loopbuf.h"
#include "traversal.h"
#include "selection.h"
#include "scales.h"
#include "voice.h"
#include "chance.h"
#include "ccmap.h"

#endif
