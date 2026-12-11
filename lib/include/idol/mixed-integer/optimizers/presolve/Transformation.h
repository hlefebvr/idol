#ifndef IDOL_PRESOLVE_TRANSFORMATION_H
#define IDOL_PRESOLVE_TRANSFORMATION_H

#include "idol/general/utils/Point.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"

namespace idol::Presolvers {
    class Transformation;
}

class idol::Presolvers::Transformation {
public:
    virtual ~Transformation() = default;

    virtual void recover_primal(PrimalPoint&) const {
        throw Exception("Primal postsolve is not supported by this presolve transformation.");
    }
    virtual void forward_primal(PrimalPoint&) const {
        throw Exception("Primal translation is not supported by this presolve transformation.");
    }
    virtual void forward_cut(TempCtr&) const {
        throw Exception("Cut translation is not supported by this presolve transformation.");
    }

    [[nodiscard]] virtual bool eliminates(const Var&) const { return false; }
    [[nodiscard]] virtual double recover_reduced_cost(const Var&, double) const {
        throw Exception("Reduced-cost postsolve is not supported by this presolve transformation.");
    }
    [[nodiscard]] virtual double recover_primal_ray(const Var&, double) const {
        throw Exception("Primal-ray postsolve is not supported by this presolve transformation.");
    }
    [[nodiscard]] virtual double recover_dual(const Ctr&, double) const {
        throw Exception("Dual postsolve is not supported by this presolve transformation.");
    }
    [[nodiscard]] virtual double recover_farkas(const Ctr&, double) const {
        throw Exception("Farkas-certificate postsolve is not supported by this presolve transformation.");
    }
};

#endif
