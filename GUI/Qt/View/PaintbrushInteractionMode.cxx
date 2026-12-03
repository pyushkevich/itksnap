#include "PaintbrushInteractionMode.h"
#include "PaintbrushRenderer.h"
#include "PaintbrushModel.h"
#include "DLSInteractionModel.h"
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
  // Ctrl+click picks a label instead of painting (#208). With the AI brush's
  // objects, it picks the object under the mouse, and with it its label
  LabelPickKind pick = this->GetLabelPickKind(ev);
  if(pick != NO_LABEL_PICK)
    {
    bool picked_object = false;
    try
    {
      picked_object = pick == PICK_ACTIVE_LABEL && m_Model->PickDLSObject(m_XSlice);
    }
    catch (std::exception &exc)
    {
      QtWarningDialog::show({ IRISWarning(exc.what()) });
      picked_object = true;
    }
    if(!picked_object)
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
      // Shift+click adds to the AI brush's selected object without asking
      m_Model->SetAddModifier(ev->modifiers() & Qt::ShiftModifier);
      if (m_Model->ProcessPushEvent(m_XSlice, this->m_LastPressLayoutCell, isright))
        ev->accept();
      this->UpdateHoverCursor();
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
    // Objects of all labels are highlighted while the pick modifier is held
    m_Model->SetPickModifier(this->IsPickModifier(ev->modifiers()));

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
      this->UpdateHoverCursor();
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
    this->UpdateHoverCursor();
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
  if (m_HoverCursorShown)
  {
    m_HoverCursorShown = false;
    this->setCursor(QCursor());
  }

  // This fixes a crash when you press quit in paintbrush mode
  if(isClientVisible())
    m_Model->ProcessMouseLeaveEvent();
}

bool
PaintbrushInteractionMode::IsPickModifier(Qt::KeyboardModifiers mods)
{
  // The same modifiers as a Ctrl/Cmd+click pick (see GetLabelPickKind)
  mods &= (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
  return mods == Qt::ControlModifier;
}

void
PaintbrushInteractionMode::UpdateHoverCursor()
{
  // A pointing hand over an object of the AI brush that a click would select
  bool over_object = m_Model->GetDLSHoverMask() != nullptr;
  if (over_object != m_HoverCursorShown)
  {
    m_HoverCursorShown = over_object;
    if (over_object)
      this->setCursor(Qt::PointingHandCursor);
    else
      this->setCursor(QCursor());
  }
}

void
PaintbrushInteractionMode::keyReleaseEvent(QKeyEvent *ev)
{
  m_Model->SetPickModifier(this->IsPickModifier(ev->modifiers()));
  this->UpdateHoverCursor();
  ev->ignore();
}

void
PaintbrushInteractionMode::keyPressEvent(QKeyEvent *ev)
{
  m_Model->SetPickModifier(this->IsPickModifier(ev->modifiers()));
  this->UpdateHoverCursor();

  // Esc deselects the AI brush's object
  DLSInteractionModel *dls = m_Model->GetActiveDLSInteractionModel();
  if (ev->key() == Qt::Key_Escape && dls && dls->UsesObjects())
  {
    dls->Deselect();
    ev->accept();
    return;
  }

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
