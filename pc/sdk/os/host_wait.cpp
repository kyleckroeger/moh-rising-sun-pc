// pcOSWaitHost: a game thread sleeps while a host thread waits for something outside the game (pc/os.h).

#include "os_internal.hpp"

#include <pc/os.h>

#include <memory>
#include <semaphore>
#include <thread>

namespace {

// One wait. Both sides hold it: a restart can leave the sleeping thread behind (pcOSReboot) before the host is done.
struct HostWait {
  void (*wait)(void*) = nullptr;
  void* arg = nullptr;
  bool done = false;  // only under the game's baton
};
using Shared = std::shared_ptr<HostWait>;

// One for every wait, as the scheduler remembers each queue it has seen; each sleeper looks at its own `done`.
OSThreadQueue g_queue;

std::mutex g_lock;
std::deque<Shared> g_jobs;
std::counting_semaphore<> g_posted{0};

// The interrupt. It owns the host thread's reference.
void finished(void* arg) {
  const std::unique_ptr<Shared> job(static_cast<Shared*>(arg));
  (*job)->done = true;
  OSWakeupThread(&g_queue);
}

void waiter() {
  pcNameHostThread("host wait");
  for (;;) {
    g_posted.acquire();
    Shared job;
    {
      std::lock_guard lk(g_lock);
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    job->wait(job->arg);
    pcOSPostInterrupt(finished, new Shared(std::move(job)));
  }
}

bool canSleep() {
  pc::os::System& s = pc::os::sys();
  pc::os::Lock lk(s.lock);
  return s.initialized && !s.lockstep && !s.sandbox && s.inHandler == 0 && s.irqEnabled;
}

}  // namespace

extern "C" BOOL pcOSWaitHost(void (*wait)(void* arg), void* arg) {
  if (!canSleep()) {
    return FALSE;
  }
  static const bool started = [] {
    std::thread(waiter).detach();
    return true;
  }();
  (void)started;
  const auto job = std::make_shared<HostWait>();
  job->wait = wait;
  job->arg = arg;
  const BOOL enabled = OSDisableInterrupts();  // the interrupt can't come between the check and the sleep
  {
    std::lock_guard lk(g_lock);
    g_jobs.push_back(job);
  }
  g_posted.release();
  while (!job->done) {
    OSSleepThread(&g_queue);
  }
  OSRestoreInterrupts(enabled);
  return TRUE;
}
