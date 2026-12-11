#include "PolygonDrawingInteractionMode.h"
#include "PolygonDrawingModel.h"
#include "QtWarningDialog.h"
#include "QtWidgetActivator.h"
#include "GenericSliceModel.h"
#include "IRISApplication.h"
#include <QMenu>
#include <QKeyEvent>
#include <QGuiApplication>

QAction *setupAction(PolygonDrawingInteractionMode *w, QMenu *menu,
                     QString icon, QString sshort, QString slong,
                     const char *slotname,
                     PolygonDrawingUIState flag1,
                     PolygonDrawingUIState flag2)
{
  QAction *action = new QAction(w);
  action->setText(slong);
  action->setIconText(sshort);
  if(icon.length())
    action->setIcon(QIcon(QString(":/root/%1.png").arg(icon)));

  // activateOnAllFlags(action, w->GetModel(), flag1, flag2);

  menu->addAction(action);

  // connect(action, SIGNAL(triggered()), w, slotname);

  return action;
}


PolygonDrawingInteractionMode ::PolygonDrawingInteractionMode(QWidget *parent, QWidget *canvasWidget)
  : SliceWindowInteractionDelegateWidget(parent, canvasWidget)
{
  m_Model = NULL;

  // Option+click moves the cursor rather than adding a point
  m_PassCursorClicks = true;
}

PolygonDrawingInteractionMode
::~PolygonDrawingInteractionMode()
{

}

void
PolygonDrawingInteractionMode
::SetModel(PolygonDrawingModel *model)
{
  m_Model = model;
  SetParentModel(model->GetParent());

  // Listen to events in the model (update buttons)
  connectITK(m_Model, StateMachineChangeEvent());
}

void PolygonDrawingInteractionMode::onModelUpdate(const EventBucket &bucket)
{
  update();
}

void PolygonDrawingInteractionMode::mousePressEvent(QMouseEvent *ev)
{
  // Ctrl+click picks a label instead of adding a point (#208). When the AI
  // lasso works with objects and no polygon is being drawn, it picks the
  // object under the mouse, and with it its label
  LabelPickKind pick = this->GetLabelPickKind(ev);
  if(pick != NO_LABEL_PICK)
    {
    bool picked_object = false;
    try
    {
      picked_object = pick == PICK_ACTIVE_LABEL &&
                      m_Model->GetState() == PolygonDrawingModel::INACTIVE_STATE &&
                      m_Model->PickDLSObject(m_XSlice);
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

  // Call the model's code
  if(ev->button() == Qt::LeftButton)
    {
    if(m_Model->ProcessPushEvent(m_XSlice(0), m_XSlice(1),
                                 ev->modifiers().testFlag(Qt::ShiftModifier)))
      {
      ev->accept();
      }
    }
  this->UpdateHover(ev->modifiers());
}

void PolygonDrawingInteractionMode::UpdateHover(Qt::KeyboardModifiers mods)
{
  // The AI lasso highlights what a click would select. A plain click always
  // starts a polygon (a lasso that starts on an object works on that object),
  // and only Ctrl/Cmd+click selects, so the highlight is only shown while the
  // pick modifier is held, and not while a polygon is being drawn
  bool active = m_Model->GetState() == PolygonDrawingModel::INACTIVE_STATE &&
                GetLabelPickKind(mods) == PICK_ACTIVE_LABEL;
  this->UpdateDLSHover(active, to_int(m_ParentModel->MapSliceToImage(m_XSlice)), mods);
}

#include <vtkRenderWindow.h>

void PolygonDrawingInteractionMode::mouseMoveEvent(QMouseEvent *ev)
{
  if(m_LabelPickInProgress)
    {
    ev->accept();
    return;
    }

  ev->ignore();
  if(this->m_LeftStatus == PRESS_ACCEPTED)
    {
    if(m_Model->ProcessDragEvent(m_XSlice(0), m_XSlice(1)))
      ev->accept();
    }
  else if (this->isHovering())
    {
    if(m_Model->ProcessMouseMoveEvent(m_XSlice(0), m_XSlice(1)))
      {
      ev->accept();
      this->updateClient();
      }
    this->UpdateHover(ev->modifiers());
    }
}

void PolygonDrawingInteractionMode::mouseReleaseEvent(QMouseEvent *ev)
{
  if(m_LabelPickInProgress)
    {
    m_LabelPickInProgress = false;
    ev->accept();
    return;
    }

  if(ev->button() == Qt::LeftButton)
    {
    if(m_Model->ProcessReleaseEvent(m_XSlice(0), m_XSlice(1)))
      {
      ev->accept();
      }
    }
  this->UpdateHover(ev->modifiers());
}

void PolygonDrawingInteractionMode
::contextMenuEvent(QContextMenuEvent *ev)
{
  // We bring up the context menu on the right click only if the option
  // is enabled. But we always bring it up if there are modifiers
  if(m_ParentModel->GetDriver()->GetGlobalState()->GetPolygonDrawingContextMenu()
     || ev->modifiers().testFlag(Qt::ControlModifier)
     || ev->modifiers().testFlag(Qt::MetaModifier))
    {
    emit contextMenuRequested();
    }
}

/* ==============================
   SLOTS
   ============================== */

void PolygonDrawingInteractionMode::onPastePolygon()
{
  m_Model->PastePolygon();
}


void PolygonDrawingInteractionMode::onAcceptPolygon()
{
  // Create a warning list
  std::vector<IRISWarning> warnings;

  // Call accept polygon code. Shift adds the AI lasso to the selected object
  // without asking
  m_Model->SetAddModifier(QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));
  m_Model->AcceptPolygon(warnings);

  // Display the warnings
  if(warnings.size())
    {
    QtWarningDialog::show(warnings);
    }
}


void PolygonDrawingInteractionMode::onSplitSelected()
{
  m_Model->SplitSelectedEdges();
}


void PolygonDrawingInteractionMode::onDeleteSelected()
{
  m_Model->DeleteSelected();
}


void PolygonDrawingInteractionMode::onClearPolygon()
{
  m_Model->Reset();
}


void PolygonDrawingInteractionMode::onCloseLoopAndEdit()
{
  m_Model->ClosePolygon();
}


void PolygonDrawingInteractionMode::onCloseLoopAndAccept()
{
  onCloseLoopAndEdit();
  onAcceptPolygon();
}


void PolygonDrawingInteractionMode::onUndoLastPoint()
{
  m_Model->DropLastPoint();
}


void PolygonDrawingInteractionMode::onCancelDrawing()
{
  m_Model->Reset();
}

void PolygonDrawingInteractionMode::keyReleaseEvent(QKeyEvent *ev)
{
  // The highlight comes and goes with the pick modifier, while the mouse is
  // in this view and no button is down
  if(m_MouseInView && this->isHovering())
    this->UpdateHover(ev->modifiers());
  SliceWindowInteractionDelegateWidget::keyReleaseEvent(ev);
}

void PolygonDrawingInteractionMode::keyPressEvent(QKeyEvent *ev)
{
  if(m_MouseInView && this->isHovering())
    this->UpdateHover(ev->modifiers());

  // Esc deselects the AI lasso's object, when no polygon is being drawn (Esc
  // cancels the polygon otherwise)
  if (m_Model->GetState() == PolygonDrawingModel::INACTIVE_STATE && this->DeselectDLSObjectOnEscape(ev))
    return;
  SliceWindowInteractionDelegateWidget::keyPressEvent(ev);
}

void
PolygonDrawingInteractionMode::enterEvent(QEnterEvent *)
{
  this->setMouseMotionTracking(true);
  m_MouseInView = true;
}

void PolygonDrawingInteractionMode::leaveEvent(QEvent *)
{
  this->setMouseMotionTracking(false);
  m_MouseInView = false;
  this->UpdateDLSHover(false, Vector3i(0, 0, 0), Qt::NoModifier);
}




