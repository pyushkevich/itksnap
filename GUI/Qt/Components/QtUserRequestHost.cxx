#include "QtUserRequestHost.h"
#include "DLSObjectChoicePopup.h"
#include "EventBucket.h"
#include "GlobalUIModel.h"
#include "LatentITKEventNotifier.h"
#include "MainImageWindow.h"
#include "SliceViewPanel.h"
#include "SNAPQtCommon.h"
#include <QInputDialog>

QtUserRequestHost::QtUserRequestHost(MainImageWindow *window, UserRequestQueue *queue)
  : QObject(window), m_Window(window), m_Queue(queue)
{
  LatentITKEventNotifier::connect(
    m_Queue, UserRequestChangeEvent(), this, SLOT(onModelUpdate(const EventBucket &)));
}

void
QtUserRequestHost::onModelUpdate(const EventBucket &)
{
  // The dialogs have an event loop of their own, so we can get here while one
  // is open. Its question may be gone, and then the dialog has to go too
  if (m_OpenId)
  {
    if (m_Dialog && m_OpenId != m_Queue->GetCurrentId())
      m_Dialog->reject();
    return;
  }

  while (m_Queue->GetCurrentRequest())
    this->AskCurrent();
}

void
QtUserRequestHost::AskCurrent()
{
  // We need a copy of the question, since it can go away while we ask
  const UserRequest request = *m_Queue->GetCurrentRequest();
  unsigned long     id = m_Queue->GetCurrentId();
  m_OpenId = id;

  std::visit(
    [&](const auto &r) {
      auto answer = this->Ask(r);
      m_OpenId = 0;
      try
      {
        if (answer)
          m_Queue->Answer<std::decay_t<decltype(r)>>(id, *answer);
        else
          m_Queue->Cancel(id);
      }
      catch (std::exception &exc)
      {
        // This is from the command that went on with the answer
        ReportNonLethalException(m_Window, exc, tr("Error"), tr("The operation could not be completed"));
      }
    },
    request);
}

bool
QtUserRequestHost::Execute(QDialog *dialog)
{
  m_Dialog = dialog;
  return dialog->exec() == QDialog::Accepted;
}

std::optional<AnnotationTextRequest::Answer>
QtUserRequestHost::Ask(const AnnotationTextRequest &request)
{
  // The text is from SliceViewPanel, where it is already translated
  QInputDialog dialog(m_Window->GetSlicePanel(request.view));
  dialog.setWindowTitle(SliceViewPanel::tr("Text Annotation"));
  dialog.setLabelText(SliceViewPanel::tr("Enter annotation text:"));
  if (!this->Execute(&dialog) || dialog.textValue().isEmpty())
    return std::nullopt;
  return to_utf8(dialog.textValue());
}

std::optional<AddOrNewObjectRequest::Answer>
QtUserRequestHost::Ask(const AddOrNewObjectRequest &request)
{
  DLSObjectChoicePopup popup(m_Window, request.interaction.prompt.type == AbstractDLSBackend::Prompt::LASSO);
  popup.PlaceNearInteraction(m_Window, request.interaction);
  if (!this->Execute(&popup) || popup.GetChoice() == DLSObjectChoiceDelegate::CANCEL)
    return std::nullopt;
  return popup.GetChoice() == DLSObjectChoiceDelegate::ADD ? AddOrNewObjectRequest::Answer::ADD
                                                           : AddOrNewObjectRequest::Answer::NEW;
}
