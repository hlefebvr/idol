//
// Created by Henri on 24/12/2026.
//

#ifndef IDOL_SHAREDINFORMATION_H
#define IDOL_SHAREDINFORMATION_H

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "idol/general/utils/exceptions/Exception.h"

namespace idol {
    class SharedInformation;
    template<class T> class SharedChannel;
    class SharesInformation;

    namespace impl {
        class SharedChannelBase {
        public:
            virtual ~SharedChannelBase() = default;
        };
    }
}

/**
 * A channel of a SharedInformation: the optimizers connected to it publish items, and each receives the items
 * published by the others. Items are never removed.
 */
template<class T>
class idol::SharedChannel : public impl::SharedChannelBase {
    std::mutex m_mutex;
    std::vector<std::pair<unsigned int, T>> m_items; // with the endpoint that published them
    unsigned int m_n_endpoints = 0;
public:
    class Endpoint {
        SharedChannel* m_channel;
        unsigned int m_id;
        unsigned int m_n_read = 0;
    public:
        Endpoint(SharedChannel& t_channel, unsigned int t_id) : m_channel(&t_channel), m_id(t_id) {}

        void publish(T t_item) {
            std::lock_guard lock(m_channel->m_mutex);
            m_channel->m_items.emplace_back(m_id, std::move(t_item));
        }

        /** The items published by the other endpoints since the last call. */
        std::vector<T> receive() {
            std::lock_guard lock(m_channel->m_mutex);
            std::vector<T> result;
            for (const unsigned int n = m_channel->m_items.size() ; m_n_read < n ; ++m_n_read) {
                const auto& [publisher, item] = m_channel->m_items[m_n_read];
                if (publisher != m_id) { result.emplace_back(item); }
            }
            return result;
        }
    };

    Endpoint connect() {
        std::lock_guard lock(m_mutex);
        return Endpoint(*this, m_n_endpoints++);
    }
};

/**
 * The information shared by optimizers that run in parallel, e.g., the relaxations of the threads of a branch-and-bound
 * algorithm. It is made of channels, identified by a name, through which the optimizers exchange items that remain
 * valid for the others, e.g., scenarios, columns or cuts. The name of a channel should identify what makes its items
 * valid for an optimizer (e.g., the variables they are defined on): optimizers that would not understand each other
 * then use different channels.
 */
class idol::SharedInformation {
    std::mutex m_mutex;
    std::map<std::string, std::unique_ptr<impl::SharedChannelBase>> m_channels;
public:
    template<class T> SharedChannel<T>& channel(const std::string& t_name) {
        std::lock_guard lock(m_mutex);
        auto& result = m_channels[t_name];
        if (!result) {
            result = std::make_unique<SharedChannel<T>>();
        }
        auto* channel = dynamic_cast<SharedChannel<T>*>(result.get());
        if (!channel) {
            throw Exception("The shared channel " + t_name + " exists with another type of items.");
        }
        return *channel;
    }
};

/**
 * Optimizers that take part in sharing information implement this interface; the others are not affected. An
 * optimizer that runs nested optimizers may pass the shared information on to them.
 */
class idol::SharesInformation {
public:
    virtual ~SharesInformation() = default;

    /** Called before the optimizations, by the algorithm that owns t_information; it outlives them. */
    virtual void share_information(SharedInformation& t_information) = 0;

    /** Gives t_information to t_optimizer if it takes part in sharing information. */
    template<class OptimizerT> static void give_if_supported(OptimizerT& t_optimizer, SharedInformation* t_information) {
        if (!t_information) { return; }
        if (auto* participant = dynamic_cast<SharesInformation*>(&t_optimizer)) {
            participant->share_information(*t_information);
        }
    }
};

#endif //IDOL_SHAREDINFORMATION_H
