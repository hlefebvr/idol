#ifndef IDOL_WRITE_TO_STRIPLIB_H
#define IDOL_WRITE_TO_STRIPLIB_H

#include <optional>
#include <string>

#include "idol/mixed-integer/modeling/annotations/Annotation.h"
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol {
    class OptimizerFactory;
}

namespace idol::DantzigWolfe {

    /**
     * Writes an unpresolved GCG `.dec` decomposition for the original model.
     *
     * Block IDs in the annotation are zero-based; the file uses one-based IDs.
     * If t_n_blocks is omitted, the count is inferred from the largest block ID.
     * Supply it to retain trailing empty blocks.
     */
    void write_decomposition(const Model& t_model,
                             const Annotation<unsigned int>& t_decomposition,
                             const std::string& t_decomposition_file,
                             std::optional<unsigned int> t_n_blocks = std::nullopt);

    /**
     * Writes the original model and its decomposition without changing t_model's optimizer.
     *
     * Reads the model file back to verify that the selected writer preserved the
     * original linear model, so a compatible Model::read_from_file backend is required.
     */
    void write_to_striplib(const Model& t_model,
                           const Annotation<unsigned int>& t_decomposition,
                           const OptimizerFactory& t_model_writer,
                           const std::string& t_model_file,
                           const std::string& t_decomposition_file,
                           std::optional<unsigned int> t_n_blocks = std::nullopt);

}

#endif // IDOL_WRITE_TO_STRIPLIB_H
