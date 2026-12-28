#pragma once
#include <QString>

namespace cad::diag {
struct SelfTestResult {bool ok=false;QString report;};
// Built-in self check (自检): geometry kernel invariants, DXF round-trip, AI request /
// parse helpers (no network), and the plugin command registry. Safe to run offline.
SelfTestResult runSelfTest();
}