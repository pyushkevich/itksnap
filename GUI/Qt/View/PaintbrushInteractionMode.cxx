#include "PaintbrushInteractionMode.h"
#include "PaintbrushRenderer.h"
#include "PaintbrushModel.h"
#include "QtWarningDialog.h"
#include "SliceViewPanel.h"

PaintbrushInteractionMode::PaintbrushInteractionMode(QWidget *parent, QWidget *canvasWidget)
  : SliceWindowInteractionDelegateWidget(parent, canvasWidget)
{
  m_Model = NULL;
}

PaintbrushInteractionMode::~PaintbrushInteractionMode()
{
}

void
PaintbrushInteractionMode
::SetModel(PaintbrushModel *model)
{
  m_Model = model;
  SetParentModel(model->GetParent());
}

void
PaintbrushInteractionMode::mousePressEvent(QMouseEvent *ev)
{
  // Ctrl+click picks a label instead of painting (#208)
  LabelPickKind pick = this->GetLabelPickKind(ev);
  if(pick != NO_LABEL_PICK)
    {
    this->PickLabelAt(pick, m_XSlice);
    m_LabelPickInProgress = true;
    ev->accept();
    return;
    }

  try
  {
    bool isleft = (ev->button() == Qt::LeftButton);
    bool isright = (ev->button() == Qt::RightButton);
    if (isleft || isright)
    {
      if (m_Model->ProcessPushEvent(m_XSlice, this->m_LastPressLayoutCell, isright))
        ev->accept();
    }
  }
  catch (IRISUserCancelException &)
  {
    // The user cancelled a deep learning request; nothing to report
  }
  catch (std::exception &exc)
  {
    QtWarningDialog::show({ IRISWarning(exc.what()) });
  }
}

void
PaintbrushInteractionMode::mouseMoveEvent(QMouseEvent *ev)
{
  if(m_LabelPickInProgress)
    {
    ev->accept();
    return;
    }

  ev->ignore();
  try
  {
    if (this->isDragging())
    {
      if (m_Model->ProcessDragEvent(m_XSlice, m_LastPressXSlice, GetNumberOfPixelsMoved(ev), false))
      {
        ev->accept();
      }
    }
    else if (this->isHovering())
    {
      if (m_Model->ProcessMouseMoveEvent(m_XSlice))
        ev->accept();
    }
  }
  catch (IRISUserCancelException &)
  {
    // The user cancelled a deep learning request; nothing to report
  }
  catch (std::exception &exc)
  {
    QtWarningDialog::show({ IRISWarning(exc.what()) });
  }
}

void
PaintbrushInteractionMode::mouseReleaseEvent(QMouseEvent *ev)
{
  if(m_LabelPickInProgress)
    {
    m_LabelPickInProgress = false;
    ev->accept();
    return;
    }

  try
  {
    if (m_Model->ProcessDragEvent(m_XSlice, m_LastPressXSlice, GetNumberOfPixelsMoved(ev), true))
    {
      ev->accept();
    }
  }
  catch (IRISUserCancelException &)
  {
    // The user cancelled a deep learning request; nothing to report
  }
  catch (std::exception &exc)
  {
    QtWarningDialog::show({ IRISWarning(exc.what()) });
  }
}

void PaintbrushInteractionMode::enterEvent(QEnterEvent *)
{
  this->setMouseMotionTracking(true);
}

void PaintbrushInteractionMode::leaveEvent(QEvent *)
{
  this->setMouseMotionTracking(false);

  // This fixes a crash when you press quit in paintbrush mode
  if(isClientVisible())
    m_Model->ProcessMouseLeaveEvent();
}

void
PaintbrushInteractionMode::keyPressEvent(QKeyEvent *ev)
{
  if (ev->key() == Qt::Key_Space)
  {
    try
    {
      m_Model->AcceptAtCursor();
    }
    catch (IRISUserCancelException &)
    {
    }
    catch (std::exception &exc)
    {
      QtWarningDialog::show({ IRISWarning(exc.what()) });
    }
  }
}


void
PaintbrushInteractionMode::onModelUpdate(const EventBucket &bucket)
{}
