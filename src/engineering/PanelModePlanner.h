#pragma once
#include "FpcMaterialPlanner.h"
#include <functional>

namespace cad::engineering::panel {
enum class LayoutStrategy { Regular, Alternating, PairFill, MultiDirection, CompareAll, Current, Automatic, Rotated, Mirror, YinYang, Ring, Radial };
struct ModeCandidate {
    LayoutStrategy strategy=LayoutStrategy::Regular;
    QString name,message;
    bool valid=false,truncated=false;
    Options options;
    Result result;
    std::optional<fpc::Scheme> material;
};
struct ModeComparison {
    QVector<ModeCandidate> candidates;
    bool cancelled=false;
};
// Material describes the WPNL being filled with SETs, not raw stock.
// Each candidate is independently generated and manufacturing-validated. Explicit
// pitch / independent inputs also retain a separately labelled current-layout
// row; regular mode fits counts at the specified pitch instead of reading pitch
// values as clearances. Failed rows retain the validator's reason.
ModeComparison compareModes(const Entity& source,const Options& options,const fpc::Material& material,
                            LayoutStrategy strategy,const NestSettings& settings={},
                            const std::function<bool()>& cancelled={},bool fastOnly=false,bool heavyOnly=false);
// Human-readable description / common use / caution for each panelization method.
QString methodNote(LayoutStrategy strategy);
}
