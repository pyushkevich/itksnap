#ifndef SLICEVIEWRENDERER_H
#define SLICEVIEWRENDERER_H

#include "GenericSliceRenderer.h"
#include "GlobalState.h"

class GlobalUIModel;
class AnnotationRenderer;
class CrosshairsRenderer;
class DeformationGridRenderer;
class DLSObjectRenderer;
class PaintbrushRenderer;
class PolygonDrawingRenderer;
class RegistrationRenderer;
class SliceWindowDecorationRenderer;
class SnakeModeRenderer;
class SnakeROIRenderer;

/**
  Draws everything in one of the slice views: the image layers, which are up to
  the parent class, and over them the crosshairs, polygons, annotations, and
  whatever the selected tool has to show.

  This is for drawing what SliceInteractionCoordinator is for the mouse. The
  view only has to give it a canvas, and to repaint when it fires an event.
*/
class SliceViewRenderer : public GenericSliceRenderer
{
public:
  irisITKObjectMacro(SliceViewRenderer, GenericSliceRenderer)

  // Set the model and the index of the slice view that is drawn
  void SetModel(GlobalUIModel *model, unsigned int index);

  // The overlays that are drawn with a tool, from the bottom to the top
  RendererDelegateList GetOverlays(ToolbarModeType mode) const;

  void Render(AbstractRenderContext *context) override;

protected:
  SliceViewRenderer();
  virtual ~SliceViewRenderer();

private:
  // The parent class only needs the slice model, but we need the others too
  using GenericSliceRenderer::SetModel;

  SmartPtr<CrosshairsRenderer>            m_CrosshairsRenderer;
  SmartPtr<PolygonDrawingRenderer>        m_PolygonDrawingRenderer;
  SmartPtr<PaintbrushRenderer>            m_PaintbrushRenderer;
  SmartPtr<DLSObjectRenderer>             m_DLSObjectRenderer;
  SmartPtr<AnnotationRenderer>            m_AnnotationRenderer;
  SmartPtr<DeformationGridRenderer>       m_DeformationGridRenderer;
  SmartPtr<SnakeModeRenderer>             m_SnakeModeRenderer;
  SmartPtr<SnakeROIRenderer>              m_SnakeROIRenderer;
  SmartPtr<RegistrationRenderer>          m_RegistrationRenderer;
  SmartPtr<SliceWindowDecorationRenderer> m_DecorationRenderer;
};

#endif // SLICEVIEWRENDERER_H
