//
// Created by Henri on 24/12/2026.
//

#ifndef IDOL_MODELINGLOCK_H
#define IDOL_MODELINGLOCK_H

#include <mutex>
#include <condition_variable>
#include <thread>

namespace idol {
    class ModelingLock;
}

/**
 * The modeling layer of idol (environments, models and their objects) is not thread-safe. When several threads run
 * idol code, e.g., the workers of a parallel branch-and-bound, each holds this lock while it runs idol code, so that
 * idol code runs in one thread at a time. A thread releases it only while an external solver works on its own data,
 * e.g., during CPXmipopt: the solves of the different threads run in parallel.
 *
 * The lock is recursive for the thread that holds it. A thread that does not hold it never waits in a Release,
 * so that sequential code pays nothing.
 */
class idol::ModelingLock {
    static inline std::mutex s_mutex;
    static inline thread_local unsigned int s_depth = 0;
    static inline thread_local bool s_is_worker = false;
public:
    /** Holds the lock for the lifetime of this object. */
    class Hold {
    public:
        Hold() {
            if (s_depth == 0) { s_mutex.lock(); }
            ++s_depth;
        }
        ~Hold() {
            if (--s_depth == 0) { s_mutex.unlock(); }
        }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
    };

    /** Releases the lock, if this thread holds it, for the lifetime of this object. No idol object may be used
     * meanwhile. */
    class Release {
        unsigned int m_depth;
    public:
        Release() : m_depth(s_depth) {
            if (m_depth > 0) {
                s_depth = 0;
                s_mutex.unlock();
            }
        }
        ~Release() {
            if (m_depth > 0) {
                s_mutex.lock();
                s_depth = m_depth;
            }
        }
        Release(const Release&) = delete;
        Release& operator=(const Release&) = delete;
    };

    /** Waits for a notification of t_condition, which must be notified under the lock; the lock is released meanwhile
     * and held again on return. The calling thread must hold the lock. */
    static void wait(std::condition_variable& t_condition) {
        const unsigned int depth = s_depth;
        std::unique_lock lock(s_mutex, std::adopt_lock);
        s_depth = 0;
        t_condition.wait(lock);
        s_depth = depth;
        lock.release();
    }

    [[nodiscard]] static bool is_held() { return s_depth > 0; }

    // Marks the current thread as one of the threads working in parallel, e.g., exploring a branch-and-bound tree.
    class Worker {
    public:
        Worker() { s_is_worker = true; }
        ~Worker() { s_is_worker = false; }
        Worker(const Worker&) = delete;
        Worker& operator=(const Worker&) = delete;
    };

    [[nodiscard]] static bool is_worker() { return s_is_worker; }

    class Section;
};

/**
 * Code that one thread at a time may run, even while it releases the modeling lock, e.g., a callback whose state is
 * shared by the threads and that solves a model. A thread waits, without the modeling lock, until the section is free.
 * The section is recursive for the thread that runs it.
 */
class idol::ModelingLock::Section {
    std::thread::id m_owner;
    unsigned int m_depth = 0;
    std::condition_variable m_is_free;
public:
    /** Runs the section for the lifetime of this object. */
    class Enter {
        Hold m_hold;
        Section& m_section;
    public:
        explicit Enter(Section& t_section) : m_section(t_section) {
            const auto id = std::this_thread::get_id();
            while (m_section.m_depth > 0 && m_section.m_owner != id) {
                ModelingLock::wait(m_section.m_is_free);
            }
            m_section.m_owner = id;
            ++m_section.m_depth;
        }
        ~Enter() {
            if (--m_section.m_depth == 0) {
                m_section.m_owner = std::thread::id();
                m_section.m_is_free.notify_all();
            }
        }
        Enter(const Enter&) = delete;
        Enter& operator=(const Enter&) = delete;
    };
};

#endif //IDOL_MODELINGLOCK_H
