//
// Created by Henri on 02/04/2026.
//

#ifndef IDOL_ABSTRACTPRESOLVER_H
#define IDOL_ABSTRACTPRESOLVER_H
#include "idol/mixed-integer/modeling/expressions/LinExpr.h"
#include "idol/mixed-integer/optimizers/presolve/Transformation.h"
#include <memory>
#include <functional>

namespace idol {
    namespace Presolvers {
        class AbstractPresolver;
        class InfoAccess;
        enum class Status { Unchanged, Modified, Infeasible, Interrupted };
    }
    class Model;
    class Presolve;
}

class idol::Presolvers::AbstractPresolver {
    friend class ::idol::Presolve;
    std::function<bool()> m_is_interrupted;
    void set_interruption_check(std::function<bool()> t_check) { m_is_interrupted = std::move(t_check); }
protected:
    static double get_min_activity(const Model& t_model, const LinExpr<Var>& t_expr);
    static double get_max_activity(const Model& t_model, const LinExpr<Var>& t_expr);
    static InfoAccess info_access();
    [[nodiscard]] bool is_interrupted() const { return m_is_interrupted && m_is_interrupted(); }
public:
    virtual ~AbstractPresolver() = default;

    virtual Status execute(Model& t_model) = 0;
    [[nodiscard]] virtual std::unique_ptr<Transformation> take_transformation() { return nullptr; }
    virtual void reset() {}
    [[nodiscard]] virtual bool is_repeatable() const { return true; }
    virtual void log_after_termination() const {}
    [[nodiscard]] virtual AbstractPresolver* clone() const = 0;
};

#endif //IDOL_ABSTRACTPRESOLVER_H
