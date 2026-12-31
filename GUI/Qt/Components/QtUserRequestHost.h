#ifndef QTUSERREQUESTHOST_H
#define QTUSERREQUESTHOST_H

#include <QObject>
#include <QPointer>
#include "UserRequestQueue.h"

class EventBucket;
class MainImageWindow;
class QDialog;

/**
  Asks the user the questions of the models (see UserRequestQueue) with Qt
  dialogs. There is an Ask() for each kind of question, which has the wording
  and shows the dialog. It returns nothing if the user cancels.
*/
class QtUserRequestHost : public QObject
{
  Q_OBJECT

public:
  // The main window has the slice views that some of the dialogs go next to
  QtUserRequestHost(MainImageWindow *window, UserRequestQueue *queue);

private slots:
  void onModelUpdate(const EventBucket &bucket);

private:
  std::optional<AnnotationTextRequest::Answer> Ask(const AnnotationTextRequest &request);
  std::optional<AddOrNewObjectRequest::Answer> Ask(const AddOrNewObjectRequest &request);

  // Ask the current question and pass on the answer
  void AskCurrent();

  // Show a dialog, and close it if its question goes away. Returns whether the
  // user accepted
  bool Execute(QDialog *dialog);

  MainImageWindow           *m_Window;
  SmartPtr<UserRequestQueue> m_Queue;

  // The dialog that is open and the id of its question
  QPointer<QDialog> m_Dialog;
  unsigned long     m_OpenId = 0;
};

#endif // QTUSERREQUESTHOST_H
