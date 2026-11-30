#pragma once
#include "FpcMaterialPlanner.h"
#include <functional>

namespace cad::engineering::panel {
enum class LayoutStrategy { Regular, Alternating, PairFill, MultiDirection, CompareAll };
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
// Each candidate is independently generated and manufacturing-validated.
ModeComparison compareModes(const Entity& source,const Options& options,const fpc::Material& material,
                            LayoutStrategy strategy,const NestSettings& settings={},
                            const std::function<bool()>& cancelled={});
}
