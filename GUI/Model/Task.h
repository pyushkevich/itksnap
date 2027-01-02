#ifndef TASK_H
#define TASK_H

#include <coroutine>
#include <exception>
#include <optional>
#include <utility>

/**
  A coroutine that can wait for the user, or for another Task, with co_await.

  We use these for commands that have to ask something in the middle. The code
  reads as if the question blocked, but while the user thinks, the program is
  back in its event loop. In the browser there is no other way to do this.

  A task does nothing until it is started. A task that another one waits for is
  started by the co_await. The outermost one is given to UserRequestQueue, which
  owns it while it waits.

  Some rules for writing them:
   - take parameters by value, since a reference may be gone after a co_await
   - after a co_await, look up layers again by their id
   - don't hold a wait cursor or a lock across a co_await
   - only use them to wait for the user, long computations still need a thread
  */
template <class T> class Task;

namespace task_detail
{
struct PromiseBase
{
  std::coroutine_handle<> waiting;
  std::exception_ptr      error;

  // When the task is done, the one that waits for it goes on
  struct FinalAwaiter
  {
    bool await_ready() noexcept { return false; }
    template <class P>
    std::coroutine_handle<> await_suspend(std::coroutine_handle<P> h) noexcept
    {
      std::coroutine_handle<> next = h.promise().waiting;
      return next ? next : std::noop_coroutine();
    }
    void await_resume() noexcept {}
  };

  std::suspend_always initial_suspend() noexcept { return {}; }
  FinalAwaiter        final_suspend() noexcept { return {}; }
  void                unhandled_exception() { error = std::current_exception(); }
};

template <class T> struct Promise : public PromiseBase
{
  std::optional<T> value;
  Task<T>          get_return_object();
  void             return_value(T v) { value.emplace(std::move(v)); }
  T                Result()
  {
    if (error)
      std::rethrow_exception(error);
    return std::move(*value);
  }
};

template <> struct Promise<void> : public PromiseBase
{
  Task<void> get_return_object();
  void       return_void() {}
  void       Result()
  {
    if (error)
      std::rethrow_exception(error);
  }
};
} // namespace task_detail

template <class T = void> class [[nodiscard]] Task
{
public:
  using promise_type = task_detail::Promise<T>;
  using Handle = std::coroutine_handle<promise_type>;

  explicit Task(Handle h) : m_Handle(h) {}
  Task(Task &&other) noexcept : m_Handle(std::exchange(other.m_Handle, {})) {}
  Task(const Task &) = delete;
  Task &operator=(const Task &) = delete;
  Task &operator=(Task &&) = delete;

  // This also drops the tasks that this one is waiting for, since they are
  // among its local variables
  ~Task()
  {
    if (m_Handle)
      m_Handle.destroy();
  }

  // For the owner of the outermost task
  std::coroutine_handle<> GetHandle() const { return m_Handle; }
  bool                    IsDone() const { return m_Handle.done(); }

  // The result of a task that is done. Throws the exception that ended it
  T GetResult() { return m_Handle.promise().Result(); }

  // Wait for this task in another one
  auto operator co_await() &&
  {
    struct Awaiter
    {
      Handle handle;
      bool   await_ready() { return false; }

      // We run the task right here, and only stop if it did. Passing control to
      // it instead, as is often done, takes tail calls, which WebAssembly does
      // not have by default. The stack would grow with each co_await in a loop
      bool await_suspend(std::coroutine_handle<> waiting)
      {
        handle.resume();
        if (handle.done())
          return false;
        handle.promise().waiting = waiting;
        return true;
      }
      T await_resume() { return handle.promise().Result(); }
    };
    return Awaiter{ m_Handle };
  }

private:
  Handle m_Handle;
};

template <class T>
Task<T>
task_detail::Promise<T>::get_return_object()
{
  return Task<T>(std::coroutine_handle<Promise<T>>::from_promise(*this));
}

inline Task<void>
task_detail::Promise<void>::get_return_object()
{
  return Task<void>(std::coroutine_handle<Promise<void>>::from_promise(*this));
}

#endif // TASK_H
