// Fork-Join-Threadpool. Der Aufrufer rechnet als Arbeiter 0 mit.
#pragma once
#include "common.hpp"
#include <condition_variable>
#include <exception>
#include <thread>

namespace ps {

class Pool {
public:
  explicit Pool(int threads, bool background = false);
  ~Pool();
  Pool(const Pool &) = delete;
  int size() const { return size_; }
  // Ruft f(i, arbeiter) für i = 0..n-1 auf, dynamisch verteilt.
  void run(int n, const std::function<void(int, int)> &f);

private:
  void loop(int id);
  void work(int id);
  int size_;
  std::vector<std::thread> th_;
  std::mutex m_, md_;
  std::condition_variable cv_, cvDone_;
  std::atomic<uint64_t> gen_{0};
  std::atomic<int> next_{0}, active_{0};
  int n_ = 0;
  const std::function<void(int, int)> *f_ = nullptr;
  std::atomic<bool> stop_{false};
  std::exception_ptr err_;
  bool bg_;
};

} // namespace ps
