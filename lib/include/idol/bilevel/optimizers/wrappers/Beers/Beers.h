//
// Created by henri on 16.12.26.
//

#ifndef IDOL_BILEVEL_BEERS_H
#define IDOL_BILEVEL_BEERS_H

#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"

namespace idol::Bilevel {
    class Description;
    class Beers;
}

/**
 * Beers (https://github.com/thkleinert/Beers), a solver for linear bilevel problems, loaded dynamically at run time
 * through its C interface.
 *
 * Beers solves optimistic LP-LP bilevel problems: every variable is continuous, at both levels, and the constraints
 * and objectives are linear. Other problems are rejected. The library is searched for in the environment variable
 * IDOL_BEERS_PATH, then in standard locations.
 */
class idol::Bilevel::Beers : public OptimizerFactoryWithDefaultParameters<Beers>, public Bilevel::OptimizerInterface {
    const Bilevel::Description* m_description = nullptr;
    std::vector<std::pair<std::string, std::string>> m_external_params;
protected:
    [[nodiscard]] Optimizer *create(const Model &t_model) const override;
public:
    Beers() = default;

    explicit Beers(const Bilevel::Description& t_description);

    Beers(const Beers& t_src) = default;
    Beers(Beers&&) noexcept = default;

    Beers& operator=(const Beers&) = delete;
    Beers& operator=(Beers&&) noexcept = delete;

    void set_bilevel_description(const Description &t_bilevel_description) override;

    /** Sets a Beers option by name, as its command line takes it, e.g., with_external_param("bilevel_greedy", "off"). */
    Beers& with_external_param(const std::string& t_param, const std::string& t_value);

    [[nodiscard]] Beers *clone() const override;

    static bool is_available();

    static std::string get_version();
};

#endif //IDOL_BILEVEL_BEERS_H
