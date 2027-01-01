#include "SliceViewRenderer.h"
#include "AnnotationModel.h"
#include "AnnotationRenderer.h"
#include "CrosshairsRenderer.h"
#include "DeformationGridRenderer.h"
#include "DLSObjectInteractionModel.h"
#include "DLSObjectRenderer.h"
#include "DLSSimpleInteractionModel.h"
#include "GenericSliceModel.h"
#include "GlobalUIModel.h"
#include "InteractiveRegistrationModel.h"
#include "PaintbrushModel.h"
#include "PaintbrushRenderer.h"
#include "PolygonDrawingModel.h"
#include "PolygonDrawingRenderer.h"
#include "RegistrationRenderer.h"
#include "SliceWindowDecorationRenderer.h"
#include "SnakeModeRenderer.h"
#include "SnakeROIModel.h"
#include "SnakeROIRenderer.h"
#include "SnakeWizardModel.h"

SliceViewRenderer::SliceViewRenderer()
{
  m_CrosshairsRenderer = CrosshairsRenderer::New();
  m_DecorationRenderer = SliceWindowDecorationRenderer::New();
  m_PolygonDrawingRenderer = PolygonDrawingRenderer::New();
  m_PaintbrushRenderer = PaintbrushRenderer::New();
  m_DLSObjectRenderer = DLSObjectRenderer::New();
  m_AnnotationRenderer = AnnotationRenderer::New();
  m_DeformationGridRenderer = DeformationGridRenderer::New();
  m_SnakeModeRenderer = SnakeModeRenderer::New();
  m_SnakeROIRenderer = SnakeROIRenderer::New();
  m_RegistrationRenderer = RegistrationRenderer::New();
}

SliceViewRenderer::~SliceViewRenderer() {}

void
SliceViewRenderer::SetModel(GlobalUIModel *model, unsigned int index)
{
  GenericSliceModel *slice_model = model->GetSliceModel(index);
  m_CrosshairsRenderer->SetModel(slice_model);
  m_DecorationRenderer->SetModel(slice_model);
  m_PaintbrushRenderer->SetModel(model->GetPaintbrushModel(index));
  m_DLSObjectRenderer->SetModel(slice_model);
  m_PolygonDrawingRenderer->SetModel(model->GetPolygonDrawingModel(index));
  m_AnnotationRenderer->SetModel(model->GetAnnotationModel(index));
  m_DeformationGridRenderer->SetModel(slice_model->GetDeformationGridModel());
  m_SnakeModeRenderer->SetModel(slice_model);
  m_SnakeROIRenderer->SetModel(model->GetSnakeROIModel(index));
  m_RegistrationRenderer->SetModel(model->GetInteractiveRegistrationModel(index));

  Superclass::SetModel(slice_model);

  // Another tool may have other overlays
  Rebroadcast(model, ToolbarModeChangeEvent(), ModelUpdateEvent());

  // The parent class listens to what changes the image layers. These are the
  // models that the overlays draw
  Rebroadcast(model->GetPolygonDrawingModel(index), StateMachineChangeEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetPolygonDrawingModel(index), ModelUpdateEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetAnnotationModel(index), StateMachineChangeEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetAnnotationModel(index), ModelUpdateEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetPaintbrushModel(index), PaintbrushModel::PaintbrushMovedEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetSnakeROIModel(index), ModelUpdateEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetInteractiveRegistrationModel(index), ModelUpdateEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetSnakeWizardModel(), IRISEvent(), ModelUpdateEvent());

  // The AI brush's objects, and what is drawn while the server works
  DLSObjectInteractionModel *dls = model->GetDLSObjectInteractionModel();
  Rebroadcast(dls, DLSObjectInteractionModel::SelectionChangeEvent(), ModelUpdateEvent());
  Rebroadcast(dls, DLSObjectInteractionModel::HoverChangeEvent(), ModelUpdateEvent());
  Rebroadcast(dls, DLSInteractionModel::InteractionStateChangeEvent(), ModelUpdateEvent());
  Rebroadcast(model->GetDLSSimpleInteractionModel(), DLSInteractionModel::InteractionStateChangeEvent(),
              ModelUpdateEvent());
}

SliceViewRenderer::RendererDelegateList
SliceViewRenderer::GetOverlays(ToolbarModeType mode) const
{
  RendererDelegateList overlays;

  // These are drawn below everything else
  overlays.push_back(m_SnakeModeRenderer);
  overlays.push_back(m_DeformationGridRenderer);
  overlays.push_back(m_CrosshairsRenderer);
  overlays.push_back(m_PolygonDrawingRenderer);
  overlays.push_back(m_AnnotationRenderer);

  // The AI brush's objects, with the brush and the lasso (it draws nothing
  // otherwise)
  overlays.push_back(m_DLSObjectRenderer);

  // Some tools have an overlay that is only drawn with them
  switch (mode)
  {
    case PAINTBRUSH_MODE: overlays.push_back(m_PaintbrushRenderer); break;
    case REGISTRATION_MODE: overlays.push_back(m_RegistrationRenderer); break;
    case ROI_MODE: overlays.push_back(m_SnakeROIRenderer); break;
    default: break;
  }

  // This is drawn on top of everything else
  overlays.push_back(m_DecorationRenderer);
  return overlays;
}

void
SliceViewRenderer::Render(AbstractRenderContext *context)
{
  // We look up the tool every time that we draw, so it does not matter who
  // hears first that it changed
  this->SetDelegates(this->GetOverlays(m_Model->GetParentUI()->GetGlobalState()->GetToolbarMode()));
  Superclass::Render(context);
}
