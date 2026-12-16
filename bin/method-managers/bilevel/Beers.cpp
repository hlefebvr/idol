//
// Created by Henri on 16/12/2026.
//

#include "Beers.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"

std::string BilevelMethods::Beers::description() const {
    return "Beers, an exact solver for LP-LP bilevel problems [https://github.com/thkleinert/Beers].";
}

std::vector<BilevelMethod::Conditions> BilevelMethods::Beers::conditions() {

    std::vector<Conditions> result;

    {
        Conditions conditions;
        conditions.requires_Beers = true;
        conditions.requires_continuous_leader = true;
        conditions.requires_continuous_follower = true;

        result.emplace_back(conditions);
    }

    return result;
}

std::unique_ptr<idol::OptimizerFactory> BilevelMethods::Beers::get_optimizer_factory(const BilevelMethodManager& t_parent) const {

    std::unique_ptr<idol::OptimizerFactory> result;

    auto beers = idol::Bilevel::Beers(t_parent.bilevel_description());
    result.reset(beers.clone());

    return result;
}
