#ifndef MPP_TEST_THREAD_BARRIER_H
#define MPP_TEST_THREAD_BARRIER_H
#include <condition_variable>
#include <mutex>
#include <stdexcept>
/** C++14 reusable rendezvous with cancellation after a participant failure.
 * The positive participant count is fixed. Join all workers before destruction.
 */
class ThreadBarrier
{
  public:
    /** Initialize an empty generation; count must be positive. */
    explicit ThreadBarrier(unsigned count) : m_count(count)
    {
        if (!count)
            throw std::invalid_argument("Empty thread barrier");
    }
    /** Wait for this generation, or throw if a peer cancelled the rendezvous. */
    void arrive_and_wait()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        if (m_cancelled)
            throw std::runtime_error("Cancelled test rendezvous");
        const unsigned generation = m_generation;
        if (++m_arrived == m_count)
        {
            m_arrived = 0;
            ++m_generation;
            m_ready.notify_all();
        }
        else
        {
            m_ready.wait(lock, [&] { return m_cancelled || m_generation != generation; });
        }
        if (m_cancelled)
            throw std::runtime_error("Cancelled test rendezvous");
    }
    /** Release waiting peers when any participant fails. */
    void cancel()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_cancelled = true;
        m_ready.notify_all();
    }

  private:
    const unsigned m_count;
    unsigned m_arrived = 0, m_generation = 0;
    bool m_cancelled = false;
    std::mutex m_mutex;
    std::condition_variable m_ready;
};
#endif
