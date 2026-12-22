#include "SliceWindowInteractionDelegateWidget.h"
#include "GenericSliceModel.h"
#include "GlobalUIModel.h"
#include "DisplayLayoutModel.h"
#include "SliceViewPanel.h"
#include "SNAPQtCommon.h"
#include "LabelPickingModel.h"
#include "DLSObjectInteractionModel.h"
#include "IRISApplication.h"
#include "IRISException.h"
#include "QtWarningDialog.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include "GenericImageData.h"

SliceWindowInteractionDelegateWidget ::SliceWindowInteractionDelegateWidget(QWidget *parent,
                                                                            QWidget *canvasWidget)
  : QtInteractionDelegateWidget(parent, canvasWidget)
{
  m_ParentModel = NULL;
  m_LastPressLayoutCell.fill(0);
}

void SliceWindowInteractionDelegateWidget::preprocessEvent(QEvent *ev)
{
  // Do the parent's processing
  QtInteractionDelegateWidget::preprocessEvent(ev);

  // Don't do nothing if slice not initialized
  if(!m_ParentModel || !m_ParentModel->IsSliceInitialized())
    return;

  // Deal with mouse events
  if(ev->type() == QEvent::MouseButtonPress ||
     ev->type() == QEvent::MouseButtonRelease ||
     ev->type() == QEvent::MouseMove ||
     ev->type() == QEvent::MouseButtonDblClick ||
     ev->type() == QEvent::ContextMenu)
    {
    // Compute the spatial location of the event
    m_XSlice = m_ParentModel->MapWindowToSlice(
                           Vector2d(m_XSpace.extract(2)));

    // Determine whether the mouse is over a layer, and if so what layer it is, and
    // whether the layer is shown as a thumbnail or not
    QPoint pos;
    if(dynamic_cast<QMouseEvent *>(ev))
      pos = dynamic_cast<QMouseEvent *>(ev)->pos();
    else if(dynamic_cast<QContextMenuEvent *>(ev))
      pos = dynamic_cast<QContextMenuEvent *>(ev)->pos();

    Vector2i x(pos.x(),
               m_ParentModel->GetSizeReporter()->GetLogicalViewportSize()[1] - pos.y());

    // The hovered over layer is stored in m_HoverOverLayer
    m_HoverOverLayer =
        m_ParentModel->GetContextLayerAtPosition(x[0], x[1], m_HoverOverLayerIsThumbnail);
    }
}

void SliceWindowInteractionDelegateWidget::postprocessEvent(QEvent *ev)
{
  QtInteractionDelegateWidget::postprocessEvent(ev);
  if(ev->type() == QEvent::MouseButtonPress && ev->isAccepted())
    {
    m_LastPressXSlice = m_XSlice;
    }
  m_HoverOverLayer = NULL;
}

bool SliceWindowInteractionDelegateWidget::IsMouseOverLayerThumbnail()
{
  return m_HoverOverLayer != NULL && m_HoverOverLayerIsThumbnail;
}

bool SliceWindowInteractionDelegateWidget::IsMouseOverFullLayer()
{
  return m_HoverOverLayer != NULL && !m_HoverOverLayerIsThumbnail;
}

SliceWindowInteractionDelegateWidget::LabelPickKind
SliceWindowInteractionDelegateWidget::GetLabelPickKind(QMouseEvent *ev)
{
  if(ev->button() != Qt::LeftButton || !IsMouseOverFullLayer())
    return NO_LABEL_PICK;
  return GetLabelPickKind(ev->modifiers());
}

SliceWindowInteractionDelegateWidget::LabelPickKind
SliceWindowInteractionDelegateWidget::GetLabelPickKind(Qt::KeyboardModifiers mods)
{
  // Only Ctrl and Shift may be held, so that other combinations keep working
  mods &= (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
  if(mods == Qt::ControlModifier)
    return PICK_ACTIVE_LABEL;
  if(mods == (Qt::ControlModifier | Qt::ShiftModifier))
    return PICK_PAINT_OVER;
  return NO_LABEL_PICK;
}

bool SliceWindowInteractionDelegateWidget::IsCursorClick(QMouseEvent *ev)
{
  Qt::KeyboardModifiers mods = ev->modifiers() &
      (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
  return ev->button() == Qt::LeftButton && mods == Qt::AltModifier;
}

bool SliceWindowInteractionDelegateWidget::eventFilter(QObject *obj, QEvent *ev)
{
  if(m_PassCursorClicks)
    {
    // A press decides whether this is a cursor click, and the moves and the
    // release that follow it go the same way, even if Option is let go of
    // in the meantime
    bool pass = false;
    switch(ev->type())
      {
      case QEvent::MouseButtonPress:
      case QEvent::MouseButtonDblClick:
        m_CursorClickInProgress = IsCursorClick(static_cast<QMouseEvent *>(ev));
        pass = m_CursorClickInProgress;
        break;
      case QEvent::MouseMove:
        pass = m_CursorClickInProgress;
        break;
      case QEvent::MouseButtonRelease:
        pass = m_CursorClickInProgress;
        if(static_cast<QMouseEvent *>(ev)->button() == Qt::LeftButton)
          m_CursorClickInProgress = false;
        break;
      default:
        break;
      }

    // Returning false lets the next mode in the chain have the event
    if(pass)
      return false;
    }

  return QtInteractionDelegateWidget::eventFilter(obj, ev);
}

bool SliceWindowInteractionDelegateWidget::DeselectDLSObjectOnEscape(QKeyEvent *ev)
{
  if(ev->key() != Qt::Key_Escape)
    return false;

  DLSInteractionModel *dls = m_ParentModel->GetParentUI()->GetActiveDLSInteractionModel();
  if(!dls || !dls->UsesObjects())
    return false;

  dls->Deselect();
  ev->accept();
  return true;
}

void SliceWindowInteractionDelegateWidget::UpdateDLSHover(bool active, const Vector3i &voxel,
                                                          Qt::KeyboardModifiers mods)
{
  m_DLSHoverActive = active;
  m_DLSHoverVoxel = voxel;

  // Only the object model highlights anything, and only while its tool is in
  // use with a deep learning model that works with objects
  GlobalUIModel *ui = m_ParentModel->GetParentUI();
  DLSObjectInteractionModel *objects = ui->GetDLSObjectInteractionModel();
  unsigned int view = m_ParentModel->GetId();
  if(active && ui->GetActiveDLSInteractionModel() == objects)
    objects->SetHover(view, voxel, GetLabelPickKind(mods) == PICK_ACTIVE_LABEL);
  else
    objects->ClearHover(view);

  // A pointing hand over a region that a click would select
  bool over = objects->GetHoverMask(view) != nullptr;
  if(over != m_DLSHoverCursorShown)
    {
    m_DLSHoverCursorShown = over;
    this->setCursor(over ? QCursor(Qt::PointingHandCursor) : QCursor());
    }
}

void SliceWindowInteractionDelegateWidget::UpdateDLSHoverModifiers(Qt::KeyboardModifiers mods)
{
  this->UpdateDLSHover(m_DLSHoverActive, m_DLSHoverVoxel, mods);
}

void SliceWindowInteractionDelegateWidget::PickLabelAt(LabelPickKind kind, const Vector3d &xSlice)
{
  // The voxel is found the same way as when clicking moves the cursor there
  Vector3i voxel = to_int(m_ParentModel->MapSliceToImage(xSlice));
  auto region = m_ParentModel->GetDriver()->GetCurrentImageData()->GetFullExtentImageRegion();
  itk::Index<3> index;
  for(unsigned int d = 0; d < 3; d++)
    index[d] = voxel[d];
  if(!region.IsInside(index))
    return;

  LabelPickingModel *picker = m_ParentModel->GetParentUI()->GetLabelPickingModel();
  if(kind == PICK_ACTIVE_LABEL)
    picker->PickActiveLabel(voxel);
  else if(kind == PICK_PAINT_OVER)
    picker->PickPaintOver(voxel);
}

void SliceWindowInteractionDelegateWidget::PickObjectOrLabelAt(LabelPickKind kind, const Vector3d &xSlice,
                                                               bool objects)
{
  DLSInteractionModel *dls = m_ParentModel->GetParentUI()->GetActiveDLSInteractionModel();
  if(!objects || kind != PICK_ACTIVE_LABEL || !dls || !dls->UsesObjects())
    {
    this->PickLabelAt(kind, xSlice);
    return;
    }

  // Outside of the segmentation there is nothing to pick, and Pick() says so
  try
    {
    dls->Pick(to_int(m_ParentModel->MapSliceToImage(xSlice)));
    }
  catch(std::exception &exc)
    {
    QtWarningDialog::show({ IRISWarning(exc.what()) });
    }
}



#include <QDebug>

Vector3d
SliceWindowInteractionDelegateWidget
::GetEventWorldCoordinates(QMouseEvent *ev, bool flipY)
{
  // Get the x,y coordinates of the event in actual pixels (retina)
  int xpix = (int) ev->position().x() * this->devicePixelRatio();
  int ypix = (int) ev->position().y() * this->devicePixelRatio();
  int hpix = (int) m_CanvasWidget->height() * this->devicePixelRatio();
  int x = xpix;
  int y = (flipY) ? hpix - 1 - ypix : ypix;

  // Get the cell size and the number of cells
  Vector2ui sz = m_ParentModel->GetSize();
  DisplayLayoutModel *dlm = m_ParentModel->GetParentUI()->GetDisplayLayoutModel();
  Vector2ui cells = dlm->GetSliceViewLayerTilingModel()->GetValue();
  int nrows = cells[0], ncols = cells[1];
  int icol, irow;

  // Determine which layout cell generated the event, unless we are dragging
  // in which case we want to use the last cell
  if(!this->isDragging())
    {
    // Which cell did the event fall in?
    icol = xpix / sz[0];
    irow = ypix / sz[1];

    // Ensure the column and row are valid, otherwise default to the first cell
    if(icol < 0 || icol >= ncols || irow < 0 || irow > nrows)
      {
      icol = 0;
      irow = 0;
      }

    // Store this for the next time
    m_LastPressLayoutCell = Vector2ui(irow, icol);
    }
  else
    {
    irow = m_LastPressLayoutCell[0];
    icol = m_LastPressLayoutCell[1];
    }

  // Unproject to get the coordinate of the event
  Vector3d xProjection(x, y, 0);

  // Get the within-cell coordinates by subtracting the corner of the cell
  xProjection[0] -= icol * m_ParentModel->GetSize()[0];
  xProjection[1] -= flipY
                    ? ((nrows - 1) - irow) * m_ParentModel->GetSize()[1]
                    : irow * m_ParentModel->GetSize()[1];
  return xProjection;
}

QWidget *
SliceWindowInteractionDelegateWidget::GetClientWidget() const
{
  return this->parentWidget();
}

void
SliceWindowInteractionDelegateWidget::setCursor(const QCursor &cursor)
{
  findParentWidget<SliceViewPanel>(this)->setCursor(cursor);
}

void
SliceWindowInteractionDelegateWidget::grabGesture(const Qt::GestureType &gesture)
{
  findParentWidget<SliceViewPanel>(this)->grabGesture(gesture);
}

void
SliceWindowInteractionDelegateWidget::setMouseMotionTracking(bool on)
{
  m_CanvasWidget->setMouseTracking(on);
}

bool
SliceWindowInteractionDelegateWidget::isClientVisible()
{
  return findParentWidget<SliceViewPanel>(this)->isVisible();
}

void
SliceWindowInteractionDelegateWidget::updateClient()
{
  m_CanvasWidget->update();
}
