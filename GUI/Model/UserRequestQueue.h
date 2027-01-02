#ifndef USERREQUESTQUEUE_H
#define USERREQUESTQUEUE_H

#include "AbstractModel.h"
#include "Task.h"
#include "UIStateSnapshot.h"
#include "UserRequest.h"
#include <any>
#include <list>
#include <optional>

class IRISApplication;

/** Fired when there is another question for the user, or no question any more */
itkEventMacro(UserRequestChangeEvent, IRISEvent)

/**
  Asks the user questions for the models, one at a time.

  A command that has to ask something is a Task. It is given to Run(), and then
  asks like this:

      auto text = co_await queue->Ask(AnnotationTextRequest{ view });
      if (!text)
        co_return;

  There is no answer if the user cancels, or if something that the question
  depends on changed in the meantime (see UIStateSnapshot).

  The view listens to UserRequestChangeEvent, shows GetCurrentRequest(), and calls
  Answer() or Cancel() with the id that it got from GetCurrentId(). Answers with
  the id of an older question are ignored. It may answer right from the event,
  since we only fire it when the task has stopped to wait.

  All of this has to be on the main thread.
  */
class UserRequestQueue : public AbstractModel
{
public:
  irisITKObjectMacro(UserRequestQueue, AbstractModel)
  FIRES(UserRequestChangeEvent)

  void SetDriver(IRISApplication *driver) { m_Driver = driver; }

  // Run a task, up to its first question. We own the task until it is done. If
  // the task throws an exception before that question, it is thrown here, and if
  // later, then from the Answer() or Cancel() that made it go on
  void Run(Task<> task);

  // Forget all of the tasks, and their questions, without going on with them.
  // For when we quit
  void DropAll();

  // The question that the user should see now, or null, and its id
  const UserRequest *GetCurrentRequest() const;
  unsigned long      GetCurrentId() const;

  // Answer the current question. The answer must be of the type that goes with
  // the question. Returns false if the question is not there any more
  template <class TRequest>
  bool Answer(unsigned long id, typename TRequest::Answer answer)
  {
    const UserRequest *r = this->GetCurrentRequest();
    if (!r || id != this->GetCurrentId() || !std::holds_alternative<TRequest>(*r))
      return false;
    this->Finish(std::any(std::move(answer)));
    return true;
  }

  // The user does not want to answer
  bool Cancel(unsigned long id);

private:
  struct Entry
  {
    unsigned long           id;
    UserRequest             request;
    int                     depends_on;
    UIStateSnapshot         before;
    std::any               *answer;
    std::coroutine_handle<> task;
  };

  // This is what a task waits for. It lives in the task, so when the task is
  // dropped, its question is too
  template <class TRequest> class Awaiter
  {
  public:
    Awaiter(UserRequestQueue *queue, TRequest request, int depends_on)
      : m_Queue(queue), m_Request(std::move(request)), m_DependsOn(depends_on) {}
    Awaiter(const Awaiter &) = delete;
    Awaiter &operator=(const Awaiter &) = delete;
    ~Awaiter()
    {
      if (m_Id)
        m_Queue->Remove(m_Id);
    }

    bool await_ready() const { return false; }
    void await_suspend(std::coroutine_handle<> task)
    {
      m_Id = m_Queue->Add(std::move(m_Request), m_DependsOn, &m_Answer, task);
    }
    std::optional<typename TRequest::Answer> await_resume()
    {
      m_Id = 0;
      if (!m_Answer.has_value())
        return std::nullopt;
      return std::any_cast<typename TRequest::Answer>(std::move(m_Answer));
    }

  private:
    UserRequestQueue *m_Queue;
    TRequest          m_Request;
    int               m_DependsOn;
    unsigned long     m_Id = 0;
    std::any          m_Answer;
  };

public:
  // Ask a question, only with co_await and in a task that was given to Run()
  template <class TRequest>
  Awaiter<TRequest> Ask(TRequest request, int depends_on = UIStateSnapshot::MAIN_IMAGE)
  {
    return Awaiter<TRequest>(this, std::move(request), depends_on);
  }

protected:
  UserRequestQueue() {}
  virtual ~UserRequestQueue();

private:
  unsigned long Add(UserRequest request, int depends_on, std::any *answer, std::coroutine_handle<> task);
  void          Remove(unsigned long id);
  void          Finish(std::any answer);
  void          Continue(std::coroutine_handle<> task);
  void          Announce();

  IRISApplication  *m_Driver = nullptr;
  std::list<Entry>  m_Entries;
  std::list<Task<>> m_Tasks;
  unsigned long     m_LastId = 0, m_AnnouncedId = 0;

  // How many tasks are running right now (one can answer or start another), and
  // whether to drop them all once they stop
  int  m_Running = 0;
  bool m_DropWhenStopped = false;
};

#endif // USERREQUESTQUEUE_H
