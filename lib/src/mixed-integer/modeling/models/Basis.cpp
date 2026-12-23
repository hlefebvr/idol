//
// Created by henri on 23.12.26.
//
#include "idol/mixed-integer/modeling/models/Basis.h"
#include "idol/general/numericals.h"

idol::BasisStatus idol::Basis::status(const Var& t_var, double t_lb, double t_ub) const {

    const bool has_lb = !is_neg_inf(t_lb);
    const bool has_ub = !is_pos_inf(t_ub);
    const auto at_a_bound = has_lb ? BasisStatus::AtLower : has_ub ? BasisStatus::AtUpper : BasisStatus::Free;

    const auto it = variables.find(t_var);
    if (it == variables.end()) {
        return at_a_bound;
    }

    switch (it->second) {
        case BasisStatus::Basic: return BasisStatus::Basic;
        case BasisStatus::AtLower: return has_lb ? BasisStatus::AtLower : at_a_bound;
        case BasisStatus::AtUpper: return has_ub ? BasisStatus::AtUpper : at_a_bound;
        case BasisStatus::Free: return at_a_bound;
    }

    return at_a_bound;
}

bool idol::Basis::is_basic(const Ctr& t_ctr) const {
    const auto it = constraints.find(t_ctr);
    return it == constraints.end() || it->second == BasisStatus::Basic;
}

idol::BasisStatus idol::Basis::tight_status(CtrType t_type) {
    return t_type == LessOrEqual ? BasisStatus::AtUpper : BasisStatus::AtLower;
}
