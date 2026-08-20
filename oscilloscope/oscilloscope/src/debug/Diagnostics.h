#pragma once

#include "../model/ScopeTypes.h"

namespace scope {
namespace debug {

void printFrame(const ScopeFrame &frame);
void printRawDump(const ScopeFrame &frame);

} // namespace debug
} // namespace scope
