#include "PaintbrushInteractionMode.h"
#include "PaintbrushRenderer.h"
#include "PaintbrushModel.h"
#include "QtWarningDialog.h"
#include "SliceViewPanel.h"

PaintbrushInteractionMode::PaintbrushInteractionMode(QWidget *parent, QWidget *canvasWidget)
  : SliceWindowInteractionDelegateWidget(parent, canvasWidget)
{
  m_Model = NULL;

  // Option+click moves the cursor rather than painting
  m_PassCursorClicks = true;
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

      // Nothing is highlighted while a stroke is drawn, since its voxels would
      // show up as a region under the mouse
      this->UpdateDLSHover(false, m_Model->GetMousePosition(), ev->modifiers());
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
      this->UpdateDLSHover(m_Model->IsMouseInside(), m_Model->GetMousePosition(), ev->modifiers());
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
    this->UpdateDLSHover(m_Model->IsMouseInside(), m_Model->GetMousePosition(), ev->modifiers());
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
  this->UpdateDLSHover(false, m_Model->GetMousePosition(), Qt::NoModifier);

  // This fixes a crash when you press quit in paintbrush mode
  if(isClientVisible())
    m_Model->ProcessMouseLeaveEvent();
}

void
PaintbrushInteractionMode::keyReleaseEvent(QKeyEvent *ev)
{
  // Objects of all labels are highlighted while the pick modifier is held
  this->UpdateDLSHoverModifiers(ev->modifiers());
  ev->ignore();
}

void
PaintbrushInteractionMode::keyPressEvent(QKeyEvent *ev)
{
  this->UpdateDLSHoverModifiers(ev->modifiers());

  // Esc deselects the AI brush's object
  if (this->DeselectDLSObjectOnEscape(ev))
    return;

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
