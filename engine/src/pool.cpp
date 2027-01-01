#include "pool.hpp"
#include "platform.hpp"

namespace ps {

static inline void relax() {
#if defined(__x86_64__)
  __builtin_ia32_pause();
#elif defined(__aarch64__)
  __asm__ __volatile__("yield");
#endif
}

Pool::Pool(int threads, bool background) : size_(std::max(1, threads)), bg_(background) {
  for (int i = 1; i < size_; i++) th_.emplace_back([this, i] { loop(i); });
}

Pool::~Pool() {
  { std::lock_guard<std::mutex> l(m_); stop_ = true; gen_++; }
  cv_.notify_all();
  for (auto &t : th_) t.join();
}

void Pool::work(int id) {
  try {
    for (;;) {
      int i = next_.fetch_add(1, std::memory_order_relaxed);
      if (i >= n_) break;
      (*f_)(i, id);
    }
  } catch (...) {
    std::lock_guard<std::mutex> l(md_);
    if (!err_) err_ = std::current_exception();
    next_.store(n_);
  }
}

void Pool::loop(int id) {
  if (bg_) lowerThreadPriority();
  uint64_t seen = 0;
  for (;;) {
    for (int s = 0; s < 3000 && gen_.load(std::memory_order_acquire) == seen; s++) relax();
    if (gen_.load(std::memory_order_acquire) == seen) {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return gen_.load() != seen; });
    }
    seen = gen_.load(std::memory_order_acquire);
    if (stop_) return;
    work(id);
    if (active_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      std::lock_guard<std::mutex> l(md_);
      cvDone_.notify_all();
    }
  }
}

void Pool::run(int n, const std::function<void(int, int)> &f) {
  if (n <= 0) return;
  if (size_ == 1 || n == 1) {
    for (int i = 0; i < n; i++) f(i, 0);
    return;
  }
  f_ = &f; n_ = n; err_ = nullptr;
  next_.store(0, std::memory_order_relaxed);
  active_.store(size_ - 1, std::memory_order_relaxed);
  { std::lock_guard<std::mutex> l(m_); gen_.fetch_add(1, std::memory_order_release); }
  cv_.notify_all();
  work(0);
  for (int s = 0; s < 3000 && active_.load(std::memory_order_acquire); s++) relax();
  if (active_.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> l(md_);
    cvDone_.wait(l, [&] { return active_.load() == 0; });
  }
  if (err_) std::rethrow_exception(err_);
}

} // namespace ps
