#ifndef IDOL_CL_JSON_OUTPUT_H
#define IDOL_CL_JSON_OUTPUT_H

#include "Arguments.h"
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol::Bilevel { class Description; }
void write_json_output(idol::Model& t_model, const Arguments& t_args,
                       const idol::Bilevel::Description* t_bilevel_description = nullptr);

#endif
