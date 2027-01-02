#include "UserRequestQueue.h"
#include "IRISApplication.h"

UserRequestQueue::~UserRequestQueue()
{
  // The questions of the tasks remove themselves from the list
  m_Tasks.clear();
}

void
UserRequestQueue::Run(Task<> task)
{
  m_Tasks.push_back(std::move(task));
  this->Continue(m_Tasks.back().GetHandle());
}

void
UserRequestQueue::DropAll()
{
  // A task can't be dropped while it runs
  if (m_Running)
  {
    m_DropWhenStopped = true;
    return;
  }

  m_Tasks.clear();
  this->Announce();
}

const UserRequest *
UserRequestQueue::GetCurrentRequest() const
{
  return m_Entries.empty() ? nullptr : &m_Entries.front().request;
}

unsigned long
UserRequestQueue::GetCurrentId() const
{
  return m_Entries.empty() ? 0 : m_Entries.front().id;
}

bool
UserRequestQueue::Cancel(unsigned long id)
{
  if (id == 0 || id != this->GetCurrentId())
    return false;
  this->Finish(std::any());
  return true;
}

unsigned long
UserRequestQueue::Add(UserRequest request, int depends_on, std::any *answer, std::coroutine_handle<> task)
{
  m_Entries.push_back({ ++m_LastId, std::move(request), depends_on, UIStateSnapshot(m_Driver), answer, task });
  return m_LastId;
}

void
UserRequestQueue::Remove(unsigned long id)
{
  m_Entries.remove_if([id](const Entry &e) { return e.id == id; });
}

void
UserRequestQueue::Finish(std::any answer)
{
  Entry entry = std::move(m_Entries.front());
  m_Entries.pop_front();

  // If what the question was about changed, the answer means nothing
  if (!(entry.before.GetChanges(UIStateSnapshot(m_Driver)) & entry.depends_on))
    *entry.answer = std::move(answer);

  this->Continue(entry.task);
}

void
UserRequestQueue::Continue(std::coroutine_handle<> task)
{
  // The queue may lose its last reference while the task runs, or in the event
  Pointer self = this;

  // Exceptions don't come out of here, the task keeps them
  m_Running++;
  task.resume();
  m_Running--;

  // If this was called from another task, that one takes care of the rest
  if (m_Running)
    return;

  // Forget the tasks that are done
  std::exception_ptr error;
  for (auto it = m_Tasks.begin(); it != m_Tasks.end();)
  {
    if (!it->IsDone())
    {
      ++it;
      continue;
    }
    try
    {
      it->GetResult();
    }
    catch (...)
    {
      if (!error)
        error = std::current_exception();
    }
    it = m_Tasks.erase(it);
  }

  if (m_DropWhenStopped)
  {
    m_DropWhenStopped = false;
    m_Tasks.clear();
  }

  this->Announce();
  if (error)
    std::rethrow_exception(error);
}

void
UserRequestQueue::Announce()
{
  if (m_AnnouncedId == this->GetCurrentId())
    return;
  m_AnnouncedId = this->GetCurrentId();
  this->InvokeEvent(UserRequestChangeEvent());
}
