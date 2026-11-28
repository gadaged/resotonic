#pragma once
#include <atomic>
#include <cstdint>

namespace tr
{
// Exactly one producer and one consumer. Each owns its private slot; the
// exchange transfers ownership of the middle slot in both directions.
// The consumer retains its last complete frame until a new one is available.
template <typename T>
class LatestSnapshot
{
public:
    void publish (const T& value) noexcept
    {
        slots[back] = value;
        back = middle.exchange (back | dirty, std::memory_order_acq_rel) & indexMask;
        sequence.fetch_add (1, std::memory_order_release);
    }

    bool read (T& out) const noexcept
    {
        if ((middle.load (std::memory_order_acquire) & dirty) != 0)
        {
            front = middle.exchange (front, std::memory_order_acq_rel) & indexMask;
            hasFrame = true;
        }
        if (hasFrame)
            out = slots[front];
        return hasFrame;
    }

    std::uint32_t seqValue() const noexcept { return sequence.load (std::memory_order_acquire); }

private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert (std::atomic<unsigned>::is_always_lock_free, "Snapshot exchange must be lock-free");
    T slots[3] {};
    unsigned back = 2;                           // producer only
    mutable unsigned front = 0;                  // consumer only
    mutable bool hasFrame = false;               // consumer only
    mutable std::atomic<unsigned> middle { 1 };
    std::atomic<std::uint32_t> sequence { 0 };
};
} // namespace tr
