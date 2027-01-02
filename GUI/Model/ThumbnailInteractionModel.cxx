#include "ThumbnailInteractionModel.h"
#include "GenericSliceModel.h"
#include "GlobalState.h"
#include "ImageWrapperBase.h"
#include "IRISApplication.h"
#include "OrthogonalSliceCursorNavigationModel.h"
#include "SNAPEventListenerCallbacks.h"
#include "UIReporterDelegates.h"

ThumbnailInteractionModel::~ThumbnailInteractionModel()
{
  if (m_SelectedLayer)
    m_SelectedLayer->RemoveObserver(m_SelectedLayerTag);
}

void ThumbnailInteractionModel::SetNavigationModel(OrthogonalSliceCursorNavigationModel *model)
{
  if (m_SelectedLayer)
    m_SelectedLayer->RemoveObserver(m_SelectedLayerTag);

  m_Model = model;
  this->SetParentModel(model->GetParent());

  m_SelectedLayer = m_ParentModel->GetDriver()->GetGlobalState()->GetSelectedLayerIdModel();
  m_SelectedLayerTag =
    AddListener(m_SelectedLayer.GetPointer(), ValueChangedEvent(), this, &Self::ClearHoveredLayer);
}

void ThumbnailInteractionModel::ClearHoveredLayer()
{
  m_ParentModel->SetHoveredImageLayerId(-1ul);
  m_ParentModel->SetHoveredImageIsThumbnail(false);
}

bool ThumbnailInteractionModel::OnPress(const SlicePointerEvent &ev)
{
  if (ev.button != SlicePointerEvent::LEFT)
    return false;

  // The zoom thumbnail is in actual pixels, with y pointing up
  double   ratio = m_ParentModel->GetSizeReporter()->GetViewportPixelRatio();
  int      height = (int)m_ParentModel->GetSizeReporter()->GetViewportSize()[1];
  Vector2i x((int)(ev.position[0] * ratio), (int)(height - ev.position[1] * ratio));
  if (m_ParentModel->IsSliceInitialized() && m_Model->CheckZoomThumbnail(x))
  {
    m_Panning = true;
    m_Model->BeginPan();
    return true;
  }

  if (!this->IsOverThumbnail())
    return false;

  // Selecting a layer may change the layout, but the layer itself stays
  if (!m_HoverLayer->IsSticky())
    m_ParentModel->GetDriver()->GetGlobalState()->SetSelectedLayerId(m_HoverLayer->GetUniqueId());
  return true;
}

bool ThumbnailInteractionModel::OnMove(const SlicePointerEvent &ev)
{
  // The view highlights the layer that the mouse is over
  if (m_HoverLayer)
  {
    m_ParentModel->SetHoveredImageLayerId(m_HoverLayer->GetUniqueId());
    m_ParentModel->SetHoveredImageIsThumbnail(m_HoverLayerIsThumbnail);
  }
  else
    this->ClearHoveredLayer();

  if (!m_Panning)
    return false;

  // Also in actual pixels
  double   ratio = m_ParentModel->GetSizeReporter()->GetViewportPixelRatio();
  Vector2d dx = (ev.position - m_LastPressPosition) * ratio;
  m_Model->ProcessThumbnailPanGesture(Vector2i(-(int)dx[0], (int)dx[1]));
  return true;
}

bool ThumbnailInteractionModel::OnRelease(const SlicePointerEvent &ev)
{
  bool used = this->OnMove(ev);
  if (m_Panning)
    m_Model->EndPan();
  m_Panning = false;
  return used;
}

bool ThumbnailInteractionModel::OnLeave(const SlicePointerEvent &)
{
  this->ClearHoveredLayer();
  return false;
}
