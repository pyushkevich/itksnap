#include "SliceViewPanel.h"
#include "ui_SliceViewPanel.h"

#include "GlobalUIModel.h"
#include "SNAPEvents.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "CrosshairsRenderer.h"
#include "PolygonDrawingRenderer.h"
#include "DeformationGridRenderer.h"
#include "PaintbrushRenderer.h"
#include "DLSObjectRenderer.h"
#include "DLSObjectInteractionModel.h"
#include "DLSSimpleInteractionModel.h"
#include "SnakeROIRenderer.h"
#include "SnakeROIModel.h"
#include "SliceWindowCoordinator.h"
#include "PolygonDrawingModel.h"
#include "PolygonDrawingRenderer.h"
#include "AnnotationModel.h"
#include "InteractiveRegistrationModel.h"
#include "AnnotationRenderer.h"
#include "QtWidgetActivator.h"
#include "SnakeModeRenderer.h"
#include "SnakeWizardModel.h"
#include "DisplayLayoutModel.h"
#include "PaintbrushModel.h"
#include "SliceWindowDecorationRenderer.h"
#include "LayerInspectorDialog.h"
#include "MainImageWindow.h"
#include "RegistrationRenderer.h"
#include "SNAPQtCommon.h"
#include "QtWarningDialog.h"
#include <QInputDialog>
#include "QtScrollbarCoupling.h"
#include "QtSliderCoupling.h"
#include "QtLabelCoupling.h"
#include <QCursor>
#include <QBitmap>
#include <QToolButton>
#include "AnnotationEditDialog.h"
#include <vtkRenderWindow.h>


#include "CrosshairsInteractionModel.h"
#include "SliceInteractionCoordinator.h"
#include "SliceInteractionEventFilter.h"

#include "GenericSliceRenderer.h"
#include "QtReporterDelegates.h"
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMessageBox>
#include <QStackedLayout>
#include <QMenu>
#include <algorithm>

#include "QtFrameBufferOpenGLWidget.h"


/**
 * Chain of interaction mode delegates and render delegates for the slice view.
 * They are in their own class to keep the code a bit more tidy.
 */
class SliceViewDelegateChain
{
  friend class SliceViewPanel;

public:
  SliceViewDelegateChain(QWidget *canvasWidget, GenericSliceRenderer *mainRenderer)
    : m_CanvasWidget(canvasWidget)
    , m_MainRenderer(mainRenderer)
  {
    // Create the interaction modes
    m_CrosshairsMode = new SliceInteractionEventFilter(canvasWidget);
    m_ZoomPanMode = new SliceInteractionEventFilter(canvasWidget);
    m_ThumbnailMode = new SliceInteractionEventFilter(canvasWidget);
    m_PolygonMode = new SliceInteractionEventFilter(canvasWidget);
    m_SnakeROIMode = new SliceInteractionEventFilter(canvasWidget);
    m_PaintbrushMode = new SliceInteractionEventFilter(canvasWidget);
    m_AnnotationMode = new SliceInteractionEventFilter(canvasWidget);
    m_RegistrationMode = new SliceInteractionEventFilter(canvasWidget);

    // Create the renderers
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

    // Configure mode map
    m_ToolbarModeMap[POLYGON_DRAWING_MODE] = std::make_pair(m_PolygonMode, nullptr);
    m_ToolbarModeMap[PAINTBRUSH_MODE] = std::make_pair(m_PaintbrushMode, m_PaintbrushRenderer);
    m_ToolbarModeMap[ANNOTATION_MODE] = std::make_pair(m_AnnotationMode, nullptr);
    m_ToolbarModeMap[REGISTRATION_MODE] = std::make_pair(m_RegistrationMode, m_RegistrationRenderer);
    m_ToolbarModeMap[ROI_MODE] = std::make_pair(m_SnakeROIMode, m_SnakeROIRenderer);
    m_ToolbarModeMap[CROSSHAIRS_MODE] = std::make_pair(m_CrosshairsMode, nullptr);
    m_ToolbarModeMap[NAVIGATION_MODE] = std::make_pair(m_ZoomPanMode, nullptr);

    // Create list of all modes
    m_AllModes.push_back(m_ThumbnailMode);
    for (auto it : m_ToolbarModeMap)
      m_AllModes.push_back(it.second.first);

    // Configure default chain
    ConfigureEventChain(CROSSHAIRS_MODE);
  }

  virtual ~SliceViewDelegateChain() {}

  void ConfigureEventChain(ToolbarModeType mode)
  {
    auto &active_ir = m_ToolbarModeMap[mode];

    // Remove all event filters from the slice view
    for (auto *mode_filter : m_AllModes)
      m_CanvasWidget->removeEventFilter(mode_filter);

    // Now add the event filters in the order in which we want them to react
    // to events. The last event filter is first to receive events, and should
    // thus be the thumbnail interaction mode. The first event filter is always
    // the crosshairs interaction mode, which is the fallback for all others.
    m_CanvasWidget->installEventFilter(this->m_CrosshairsMode);

    // If the current mode is not crosshairs mode, add it as the filter
    if (active_ir.first != this->m_CrosshairsMode)
      m_CanvasWidget->installEventFilter(active_ir.first);

    // Modes that draw or edit let Option+click through, and then the
    // crosshairs mode moves the cursor with it (in crosshairs mode itself,
    // Option+click pans)
    if (m_CrosshairsModel)
      m_CrosshairsModel->SetAltClickMovesCursor(active_ir.first->GetModel()->GetPassCursorClicks());

    // The last guy in the chain is the thumbnail interactor
    m_CanvasWidget->installEventFilter(this->m_ThumbnailMode);

    // Configure the renderers in desired order
    GenericSliceRenderer::RendererDelegateList renderer_delegates;

    // These renderers render below everything else
    renderer_delegates.push_back(m_SnakeModeRenderer);
    renderer_delegates.push_back(m_DeformationGridRenderer);
    renderer_delegates.push_back(m_CrosshairsRenderer);
    renderer_delegates.push_back(m_PolygonDrawingRenderer);
    renderer_delegates.push_back(m_AnnotationRenderer);

    // The AI brush's objects, with the brush and the lasso (it draws nothing
    // otherwise)
    renderer_delegates.push_back(m_DLSObjectRenderer);

    // This is the mode-specific renderer
    if(active_ir.second)
      renderer_delegates.push_back(active_ir.second);

    // These renderers render on top of everything else
    renderer_delegates.push_back(m_DecorationRenderer);

    // Send the delegates
    m_MainRenderer->SetDelegates(renderer_delegates);
  }

  void SetModel(GlobalUIModel *model, unsigned int index)
  {
    // Initialize the interaction modes
    SliceInteractionCoordinator *sic = model->GetSliceInteractionCoordinator(index);
    m_CrosshairsModel = dynamic_cast<CrosshairsInteractionModel *>(sic->GetMode(::CROSSHAIRS_MODE));
    m_CrosshairsMode->SetModel(m_CrosshairsModel);
    m_ZoomPanMode->SetModel(sic->GetMode(::NAVIGATION_MODE));
    m_ThumbnailMode->SetModel(sic->GetThumbnailMode());
    m_PolygonMode->SetModel(sic->GetMode(::POLYGON_DRAWING_MODE));
    m_SnakeROIMode->SetModel(sic->GetMode(::ROI_MODE));
    m_PaintbrushMode->SetModel(sic->GetMode(::PAINTBRUSH_MODE));
    m_AnnotationMode->SetModel(sic->GetMode(::ANNOTATION_MODE));
    m_RegistrationMode->SetModel(sic->GetMode(::REGISTRATION_MODE));

    // Initialize the renderers
    m_CrosshairsRenderer->SetModel(model->GetSliceModel(index));
    m_DecorationRenderer->SetModel(model->GetSliceModel(index));
    m_PaintbrushRenderer->SetModel(model->GetPaintbrushModel(index));
    m_DLSObjectRenderer->SetModel(model->GetSliceModel(index));
    m_PolygonDrawingRenderer->SetModel(model->GetPolygonDrawingModel(index));
    m_AnnotationRenderer->SetModel(model->GetAnnotationModel(index));
    m_DeformationGridRenderer->SetModel(model->GetSliceModel(index)->GetDeformationGridModel());
    m_SnakeModeRenderer->SetModel(model->GetSliceModel(index));
    m_SnakeROIRenderer->SetModel(model->GetSnakeROIModel(index));
    m_RegistrationRenderer->SetModel(model->GetInteractiveRegistrationModel(index));
  }

private:
  // The widget that is rendered on
  QWidget *m_CanvasWidget;

  // Renderer that does the main rendering and accepts delegates
  GenericSliceRenderer *m_MainRenderer;

  // Interaction modes
  SliceInteractionEventFilter   *m_CrosshairsMode, *m_ZoomPanMode, *m_ThumbnailMode;
  SliceInteractionEventFilter   *m_SnakeROIMode, *m_RegistrationMode, *m_PolygonMode, *m_PaintbrushMode;
  SliceInteractionEventFilter   *m_AnnotationMode;

  // The model for the crosshairs mode
  CrosshairsInteractionModel *m_CrosshairsModel = nullptr;

  // Renderers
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

  // Map from toolbar mode to interaction mode
  using IRPair = std::pair<SliceInteractionEventFilter *, SliceRendererDelegate *>;
  std::map<ToolbarModeType, IRPair> m_ToolbarModeMap;

  // All modes including those that don't correspond to a toolbar mode
  std::list<QObject *> m_AllModes;
};


SliceViewPanel::SliceViewPanel(QWidget *parent) :
    SNAPComponent(parent),
    ui(new Ui::SliceViewPanel)
{
  ui->setupUi(this);

  // Initialize
  m_GlobalUI = NULL;
  m_SliceModel = NULL;

  // Also lay out the pages
  QStackedLayout *loPages = new QStackedLayout();
  loPages->addWidget(ui->pageDefault);
  loPages->addWidget(ui->pagePolygonDraw);
  loPages->addWidget(ui->pagePolygonEdit);
  loPages->addWidget(ui->pagePolygonInactive);
  loPages->addWidget(ui->pageAnnotateLineActive);
  loPages->addWidget(ui->pageAnnotateSelect);
  delete ui->toolbar->layout();
  ui->toolbar->setLayout(loPages);

  // Set page size on the slice position widget
  ui->inSlicePosition->setPageStep(5);

  // Set up the drawing cursor
  QBitmap bmBitmap(":/root/crosshair_cursor_bitmap.png");
  QBitmap bmMask(":/root/crosshair_cursor_mask.png");
  m_DrawingCrosshairCursor = new QCursor(bmBitmap, bmMask, 7, 7);

  // New stuff - set up the target panel for QPainter
  QHBoxLayout *lo = new QHBoxLayout(ui->sliceViewNew);
  lo->setContentsMargins(0,0,0,0);
  lo->setSpacing(0);
  ui->sliceViewNew->setLayout(lo);
  auto *canvas = new QtFrameBufferOpenGLWidget(ui->sliceViewNew); //  FrameBufferOpenGLWidget(ui->sliceViewNew);
  canvas->grabGesture(Qt::PinchGesture);
  this->grabGesture(Qt::PinchGesture);
  lo->addWidget(canvas);

  // Create a renderer
  m_Renderer = GenericSliceRenderer::New();
  canvas->SetRenderer(m_Renderer.GetPointer());
  m_RendererCanvas = canvas;
  m_RendererCanvas->setObjectName("sliceViewCanvas");

  // Create a viewport reporter and associate it with the main stack
  // TODO: eventually this should just be m_RendererCanvas
  m_ViewportReporter = QtViewportReporter::New();
  m_ViewportReporter->SetClientWidget(m_RendererCanvas);

  // Create the interaction modes
  m_DelegateChain = new SliceViewDelegateChain(m_RendererCanvas, m_Renderer);

  // Configure wheel event target on crosshairs mode
  m_DelegateChain->m_CrosshairsMode->SetWheelEventTargetWidget(ui->inSlicePosition);

  // Configure the context tool button
  m_ContextToolButton = CreateContextToolButton(m_RendererCanvas);

  // Connect the toolbar buttons and the menu items of the polygon mode
  auto connect_polygon = [this](QAction *action, void (PolygonDrawingModel::*method)()) {
    connect(action, &QAction::triggered, this,
            [this, method]() { (m_GlobalUI->GetPolygonDrawingModel(m_Index)->*method)(); });
  };
  connect_polygon(ui->actionPaste, &PolygonDrawingModel::PastePolygon);
  connect_polygon(ui->actionClearDrawing, &PolygonDrawingModel::Reset);
  connect_polygon(ui->actionComplete, &PolygonDrawingModel::ClosePolygon);
  connect_polygon(ui->actionDeleteSelected, &PolygonDrawingModel::DeleteSelected);
  connect_polygon(ui->actionClearPolygon, &PolygonDrawingModel::Reset);
  connect_polygon(ui->actionSplitSelected, &PolygonDrawingModel::SplitSelectedEdges);
  connect_polygon(ui->actionUndo, &PolygonDrawingModel::DropLastPoint);
  connect(ui->actionAccept, &QAction::triggered, this, &SliceViewPanel::AcceptPolygon);

  // First close the polygon, then accept it
  connect_polygon(ui->actionCompleteAndAccept, &PolygonDrawingModel::ClosePolygon);
  connect(ui->actionCompleteAndAccept, &QAction::triggered, this, &SliceViewPanel::AcceptPolygon);

  // This action has no button, so we add it to the panel for its Ctrl+Return
  // to work. Each slice view has its own copy, hence the narrower context
  ui->actionCompleteAndAccept->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  addAction(ui->actionCompleteAndAccept);

  // Create the popup menus for the polygon mode
  QString menuStyle = "font-size: 12px;";
  m_MenuPolyInactive = new QMenu(this);
  m_MenuPolyInactive->setStyleSheet(menuStyle);
  m_MenuPolyInactive->addAction(ui->actionPaste);

  m_MenuPolyDrawing = new QMenu(this);
  m_MenuPolyDrawing->setStyleSheet(menuStyle);
  m_MenuPolyDrawing->addAction(ui->actionComplete);
  m_MenuPolyDrawing->addAction(ui->actionCompleteAndAccept);
  m_MenuPolyDrawing->addAction(ui->actionUndo);
  m_MenuPolyDrawing->addAction(ui->actionClearDrawing);

  m_MenuPolyEditing = new QMenu(this);
  m_MenuPolyEditing->setStyleSheet(menuStyle);
  m_MenuPolyEditing->addAction(ui->actionAccept);
  m_MenuPolyEditing->addAction(ui->actionDeleteSelected);
  m_MenuPolyEditing->addAction(ui->actionSplitSelected);
  m_MenuPolyEditing->addAction(ui->actionClearPolygon);

  // Connect the actions to the toolbar buttons (sucks to do this by hand)
  ui->btnAcceptPolygon->setDefaultAction(ui->actionAccept);
  ui->btnPastePolygon->setDefaultAction(ui->actionPaste);
  ui->btnClearDrawing->setDefaultAction(ui->actionClearDrawing);
  ui->btnCloseLoop->setDefaultAction(ui->actionComplete);
  ui->btnDeleteNodes->setDefaultAction(ui->actionDeleteSelected);
  ui->btnDeletePolygon->setDefaultAction(ui->actionClearPolygon);
  ui->btnSplitNodes->setDefaultAction(ui->actionSplitSelected);
  ui->btnUndoLast->setDefaultAction(ui->actionUndo);

  ui->btnAnnotationAcceptLine->setDefaultAction(ui->actionAnnotationAcceptLine);
  ui->btnAnnotationClearLine->setDefaultAction(ui->actionAnnotationClearLine);
  ui->btnAnnotationSelectAll->setDefaultAction(ui->actionAnnotationSelectAll);
  ui->btnAnnotationEdit->setDefaultAction(ui->actionAnnotationEdit);
  ui->btnAnnotationDeleteSelected->setDefaultAction(ui->actionAnnotationDelete);
  ui->btnAnnotationNext->setDefaultAction(ui->actionAnnotationNext);
  ui->btnAnnotationPrevious->setDefaultAction(ui->actionAnnotationPrevious);
}

SliceViewPanel::~SliceViewPanel()
{
  delete ui;
  delete m_DrawingCrosshairCursor;
  delete m_DelegateChain;
}

void SliceViewPanel::Initialize(GlobalUIModel *model, unsigned int index)
{
  // Store the model
  this->m_GlobalUI = model;
  this->m_Index = index;

  // Get the slice model
  m_SliceModel = m_GlobalUI->GetSliceModel(index);

  // Assign the viewport reporter to the model
  m_SliceModel->SetSizeReporter(m_ViewportReporter.GetPointer());

  // The back and forward buttons use the actions in the Navigation menu, so
  // they are enabled and disabled along with them
  ui->btnCursorBack->setDefaultAction(FindUpstreamAction(this, "actionCursorBack"));
  ui->btnCursorForward->setDefaultAction(FindUpstreamAction(this, "actionCursorForward"));

  // Clicking the zoom to fit button cycles through the fit targets, and its
  // menu lets the user pick a target, or center things
  QMenu *zoom_menu = new QMenu(ui->btnZoomToFit);
  zoom_menu->setObjectName("menuZoomToFit");
  m_FitTargetActions.clear();
  m_FitTargetActions << zoom_menu->addAction(tr("Fit All Layers"))
                     << zoom_menu->addAction(tr("Fit Main Image"))
                     << zoom_menu->addAction(tr("Fit Segmentation"));
  m_FitTargetActions[FIT_SCENE]->setObjectName("actionFitScene");
  m_FitTargetActions[FIT_MAIN_IMAGE]->setObjectName("actionFitMainImage");
  m_FitTargetActions[FIT_SEGMENTATION]->setObjectName("actionFitSegmentation");
  for(int t = 0; t < m_FitTargetActions.size(); t++)
    {
    m_FitTargetActions[t]->setCheckable(true);
    connect(m_FitTargetActions[t], &QAction::triggered, this, [this, t]() {
      m_GlobalUI->GetSliceCoordinator()->ResetViewToFitInOneWindow(m_Index, (ZoomFitTarget) t);
      });
    }
  zoom_menu->addSeparator();
  m_CenterViewAction = zoom_menu->addAction(tr("Center View on Cursor"));
  m_CenterViewAction->setObjectName("actionCenterViewOnCursor");
  connect(m_CenterViewAction, &QAction::triggered, this, [this]() {
    m_SliceModel->CenterViewOnCursor();
    });
  zoom_menu->addAction(FindUpstreamAction(this, "actionCursorReset"));
  zoom_menu->addAction(FindUpstreamAction(this, "actionResetView"));
  connect(zoom_menu, &QMenu::aboutToShow, this, &SliceViewPanel::UpdateZoomMenu);
  ui->btnZoomToFit->setMenu(zoom_menu);
  ui->btnZoomToFit->setPopupMode(QToolButton::MenuButtonPopup);

  // Initialize the interaction modes
  m_DelegateChain->SetModel(model, index);

  // Listen to cursor change events, which require a repaint of the slice view
  connectITK(m_GlobalUI->GetDriver(), CursorUpdateEvent());
  connectITK(m_GlobalUI->GetDriver(), ReferenceSpaceGeometryChangeEvent());

  // Add listener for changes to the model
  connectITK(m_SliceModel, ModelUpdateEvent());

  // Listen to the interaction modes, for the mouse cursor and the warnings
  SliceInteractionCoordinator *sic = m_GlobalUI->GetSliceInteractionCoordinator(index);
  connectITK(sic, SliceInteractionModel::MouseCursorChangeEvent());
  connectITK(sic, SliceInteractionModel::InteractionWarningEvent());

  // Listen to toolbar change events
  connectITK(m_GlobalUI, ToolbarModeChangeEvent());

  // Listen to polygon and annotation model state change events
  connectITK(m_GlobalUI->GetPolygonDrawingModel(index), StateMachineChangeEvent());
  connectITK(m_GlobalUI->GetPolygonDrawingModel(index), ModelUpdateEvent());
  connectITK(m_GlobalUI->GetAnnotationModel(index), StateMachineChangeEvent());

  // Listen to the Snake ROI model too
  connectITK(m_GlobalUI->GetSnakeROIModel(index),
             ModelUpdateEvent());

  // Listen to paintbrush motion
  connectITK(m_GlobalUI->GetPaintbrushModel(index),
             PaintbrushModel::PaintbrushMovedEvent());

  // Listen to the AI brush's selected object, and to the object highlighted
  // under the mouse (which may move from this view to another)
  connectITK(m_GlobalUI->GetDLSObjectInteractionModel(),
             DLSObjectInteractionModel::SelectionChangeEvent());
  connectITK(m_GlobalUI->GetDLSObjectInteractionModel(),
             DLSObjectInteractionModel::HoverChangeEvent());

  // Listen to the AI brush and lasso starting and finishing an interaction
  // (what was drawn is shown while the server works on it)
  connectITK(m_GlobalUI->GetDLSObjectInteractionModel(),
             DLSInteractionModel::InteractionStateChangeEvent());
  connectITK(m_GlobalUI->GetDLSSimpleInteractionModel(),
             DLSInteractionModel::InteractionStateChangeEvent());

  // Listen to annotation changes, and to the request for the text of one
  connectITK(m_GlobalUI->GetAnnotationModel(index), AnnotationModel::AnnotationTextNeededEvent());
  connectITK(m_GlobalUI->GetAnnotationModel(index), ModelUpdateEvent());

  // Listen to registration changes
  connectITK(m_GlobalUI->GetInteractiveRegistrationModel(index), ModelUpdateEvent());

  // Listen to all (?) events from the snake wizard as well
  connectITK(m_GlobalUI->GetSnakeWizardModel(), IRISEvent());

  // Widget coupling
  makeCoupling(ui->inSlicePosition, m_SliceModel->GetSliceIndexModel());  
  makeCoupling(ui->lblSliceInfo, m_SliceModel->GetSliceIndexTextModel());

  // Activation
  activateOnFlag(this, m_GlobalUI, UIF_BASEIMG_LOADED);

  // Activation for the tile/thumb controls
  activateOnFlag(ui->btnToggleLayout, m_GlobalUI, UIF_MULTIPLE_BASE_LAYERS,
                 QtWidgetActivator::HideInactive);

  // Set up activation for polygon buttons
  PolygonDrawingModel *pm = m_GlobalUI->GetPolygonDrawingModel(index);

  activateOnAllFlags(ui->actionAccept, pm, UIF_EDITING, UIF_HAVEPOLYGON);
  activateOnAllFlags(ui->actionPaste, pm, UIF_INACTIVE, UIF_HAVECACHED);
  activateOnAllFlags(ui->actionClearDrawing, pm, UIF_DRAWING, UIF_HAVEPOLYGON);
  activateOnAllFlags(ui->actionComplete, pm, UIF_DRAWING, UIF_HAVEPOLYGON);
  activateOnAllFlags(ui->actionCompleteAndAccept, pm, UIF_DRAWING, UIF_HAVEPOLYGON);
  activateOnAllFlags(ui->actionDeleteSelected, pm, UIF_EDITING, UIF_HAVE_VERTEX_SELECTION);
  activateOnAllFlags(ui->actionSplitSelected, pm, UIF_EDITING, UIF_HAVE_EDGE_SELECTION);
  activateOnAllFlags(ui->actionUndo, pm, UIF_DRAWING, UIF_HAVEPOLYGON);
  activateOnAllFlags(ui->actionClearPolygon, pm, UIF_EDITING, UIF_HAVEPOLYGON);

  // Set up activation from the annotation model
  AnnotationModel *am = m_GlobalUI->GetAnnotationModel(index);

  activateOnFlag(ui->actionAnnotationAcceptLine, am, AnnotationModel::UIF_LINE_MODE_DRAWING);
  activateOnFlag(ui->actionAnnotationClearLine, am, AnnotationModel::UIF_LINE_MODE_DRAWING);
  activateOnFlag(ui->actionAnnotationEdit, am, AnnotationModel::UIF_SELECTION_SINGLE);
  activateOnFlag(ui->actionAnnotationDelete, am, AnnotationModel::UIF_SELECTION_ANY);
  activateOnFlag(ui->actionAnnotationNext, am, AnnotationModel::UIF_ANNOTATIONS_EXIST);
  activateOnFlag(ui->actionAnnotationPrevious, am, AnnotationModel::UIF_ANNOTATIONS_EXIST);
  activateOnFlag(ui->actionAnnotationPrevious, am, AnnotationModel::UIF_ANNOTATIONS_EXIST);

  // Update the expand view button
  this->UpdateExpandViewButton();

  // Listen to the events affecting the expand view button
  DisplayLayoutModel *dlm = m_GlobalUI->GetDisplayLayoutModel();
  connectITK(dlm, DisplayLayoutModel::ViewPanelLayoutChangeEvent());
  connectITK(dlm, DisplayLayoutModel::LayerLayoutChangeEvent());

  // Arrange the rendering overlays and widgets based on current mode
  this->OnToolbarModeChange();

  // Listen for hover changes to move and activate widgets
  connectITK(m_SliceModel->GetHoveredImageLayerIdModel(), ValueChangedEvent(),
             SLOT(OnHoveredLayerChange(const EventBucket &)));

  connectITK(m_SliceModel->GetHoveredImageIsThumbnailModel(), ValueChangedEvent(),
             SLOT(OnHoveredLayerChange(const EventBucket &)));

  // Connect renderer to model
  m_Renderer->SetModel(m_SliceModel);
  connectITK(m_Renderer, IRISEvent());

  // Correct all the subrenderers to their models
}

void SliceViewPanel::contextMenuEvent(QContextMenuEvent *ev)
{
  // Over the thumbnail of a layer, we show the context menu from the row of
  // the layer in the layer inspector
  QPoint pos = m_RendererCanvas->mapFromGlobal(ev->globalPos());
  bool is_thumbnail = false;
  ImageWrapperBase *layer = nullptr;
  if(m_SliceModel && m_SliceModel->IsSliceInitialized() && m_RendererCanvas->rect().contains(pos))
    layer = m_SliceModel->GetContextLayerAtPosition(
      pos.x(), (int) m_ViewportReporter->GetLogicalViewportSize()[1] - pos.y(), is_thumbnail);

  if(layer && is_thumbnail)
    {
    LayerInspectorDialog *inspector = findParentWidget<MainImageWindow>(this)->GetLayerInspector();
    if(QMenu *menu = inspector->GetLayerContextMenu(layer))
      menu->popup(QCursor::pos());
    return;
    }

  // The polygon mode has menus too. We bring them up on the right click only if
  // the option is enabled. But we always bring them up if there are modifiers
  GlobalState *gs = m_GlobalUI ? m_GlobalUI->GetGlobalState() : nullptr;
  if(gs && gs->GetToolbarMode() == POLYGON_DRAWING_MODE && m_RendererCanvas->rect().contains(pos) &&
     (gs->GetPolygonDrawingContextMenu() || (ev->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))))
    {
    this->onContextMenu();
    return;
    }

  SNAPComponent::contextMenuEvent(ev);
}

void SliceViewPanel::AcceptPolygon()
{
  PolygonDrawingModel *model = m_GlobalUI->GetPolygonDrawingModel(m_Index);
  std::vector<IRISWarning> warnings;

  // Shift adds the AI lasso to the selected object without asking
  model->SetAddModifier(QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));
  model->AcceptPolygon(warnings);
  if(warnings.size())
    QtWarningDialog::show(warnings);
}

void SliceViewPanel::PromptForAnnotationText()
{
  bool ok;
  QString text = QInputDialog::getText(this, tr("Text Annotation"), tr("Enter annotation text:"), QLineEdit::Normal,
                                       QString(), &ok);
  if(ok && text.length())
    {
    AnnotationModel *model = m_GlobalUI->GetAnnotationModel(m_Index);
    model->SetCurrentAnnotationText(to_utf8(text));
    model->AcceptLine();
    }
}

void SliceViewPanel::keyPressEvent(QKeyEvent *ev)
{
  // Keys that the slice view does not use come here
  if(ev->key() == Qt::Key_G && (ev->modifiers() & Qt::AltModifier) && (ev->modifiers() & Qt::ShiftModifier))
    {
    QMessageBox::StandardButton reply = QMessageBox::question(
      this,
      tr("Crash simulation"),
      tr("This key combination simulates a crash in ITK-SNAP. Do you want ITK-SNAP to crash now?"),
      QMessageBox::Yes | QMessageBox::No);
    if(reply == QMessageBox::Yes)
      throw std::runtime_error("Simulated uncaught exception");
    return;
    }

  SNAPComponent::keyPressEvent(ev);
}

void
SliceViewPanel::onModelUpdate(const EventBucket &eb)
{
  if (eb.HasEvent(ToolbarModeChangeEvent()) || eb.HasEvent(StateMachineChangeEvent()))
  {
    OnToolbarModeChange();
  }
  if (eb.HasEvent(DisplayLayoutModel::ViewPanelLayoutChangeEvent()) ||
      eb.HasEvent(DisplayLayoutModel::LayerLayoutChangeEvent()))
  {
    UpdateExpandViewButton();
  }

  // The mouse cursor of the tool
  SliceInteractionCoordinator *sic = m_GlobalUI->GetSliceInteractionCoordinator(m_Index);
  if (eb.HasEvent(SliceInteractionModel::MouseCursorChangeEvent(), sic))
  {
    switch (sic->GetMouseCursor())
    {
      case MOUSE_CURSOR_POINTING_HAND: m_RendererCanvas->setCursor(Qt::PointingHandCursor); break;
      case MOUSE_CURSOR_OPEN_HAND: m_RendererCanvas->setCursor(Qt::OpenHandCursor); break;
      case MOUSE_CURSOR_CLOSED_HAND: m_RendererCanvas->setCursor(Qt::ClosedHandCursor); break;
      default: m_RendererCanvas->setCursor(Qt::ArrowCursor); break;
    }
  }

  // The warning is shown once we are done here, since the dialog has an event
  // loop of its own
  if (eb.HasEvent(SliceInteractionModel::InteractionWarningEvent(), sic))
  {
    IRISWarning warning = sic->GetLastWarning();
    QMetaObject::invokeMethod(this, [warning]() { QtWarningDialog::show({ warning }); }, Qt::QueuedConnection);
  }

  // So does the prompt for the text of an annotation
  if (eb.HasEvent(AnnotationModel::AnnotationTextNeededEvent(), m_GlobalUI->GetAnnotationModel(m_Index)))
    QMetaObject::invokeMethod(this, &SliceViewPanel::PromptForAnnotationText, Qt::QueuedConnection);

  // The drawing in progress of the AI brush or lasso changes with every mouse
  // move while a stroke is drawn, and it is only shown in the view it is
  // drawn in. So if that is all that changed, the other views don't need to
  // be drawn again (the result is a segmentation change, for all views)
  size_t n_drawing = 0;
  bool drawn_here = false;
  for (DLSInteractionModel *dls : { (DLSInteractionModel *)m_GlobalUI->GetDLSObjectInteractionModel(),
                                    (DLSInteractionModel *)m_GlobalUI->GetDLSSimpleInteractionModel() })
  {
    if (eb.HasEvent(DLSInteractionModel::InteractionStateChangeEvent(), dls))
    {
      n_drawing++;
      drawn_here = drawn_here || dls->GetDrawingView() == m_Index;
    }
  }
  if (n_drawing > 0 && n_drawing == eb.GetSize() && !drawn_here)
    return;

  // this is causing crash on Linux
  m_RendererCanvas->update();
}

void SliceViewPanel::SetActiveMode(QWidget *mode, bool clearChildren)
{
  // If the widget does not have a stacked layout, do nothing, we've reached
  // the end of the recursion
  QStackedLayout *loParent =
      dynamic_cast<QStackedLayout *>(mode->parentWidget()->layout());

  if(loParent)
    {
    // Set the mode as the current widget in the parent
    loParent->setCurrentWidget(mode);

    // Make sure the parent widget is also the current widget
    SetActiveMode(mode->parentWidget(), false);

    // Make sure no children are selected
    if(clearChildren)
      {
      // If the selected mode has child modes, make sure none is selected
      QStackedLayout *lo = dynamic_cast<QStackedLayout *>(mode->layout());
      if(lo)
        lo->setCurrentIndex(0);
      }
    }
}

void
SliceViewPanel::SaveScreenshot(const std::string &filename)
{
  auto *w = dynamic_cast<QtFrameBufferOpenGLWidget *>(m_RendererCanvas);
  if (w)
  {
    w->setScreenshotRequest(filename);
    w->update();
  }
}

void SliceViewPanel::OnToolbarModeChange()
{
  auto tb_mode = m_GlobalUI->GetGlobalState()->GetToolbarMode();

  // Configure the interaction mode widgets' event chain and the renderer
  // order
  m_DelegateChain->ConfigureEventChain(tb_mode);

  // Need to change to the appropriate page
  QStackedLayout *loPages =
      static_cast<QStackedLayout *>(ui->toolbar->layout());
  if(m_GlobalUI->GetGlobalState()->GetToolbarMode() == POLYGON_DRAWING_MODE)
    {
    switch(m_GlobalUI->GetPolygonDrawingModel(m_Index)->GetState())
      {
      case PolygonDrawingModel::DRAWING_STATE:
        loPages->setCurrentWidget(ui->pagePolygonDraw); break;
      case PolygonDrawingModel::EDITING_STATE:
        loPages->setCurrentWidget(ui->pagePolygonEdit); break;
      case PolygonDrawingModel::INACTIVE_STATE:
        loPages->setCurrentWidget(ui->pagePolygonInactive); break;
      }
    }
  else if(m_GlobalUI->GetGlobalState()->GetToolbarMode() == ANNOTATION_MODE)
    {
    AnnotationModel *am = m_GlobalUI->GetAnnotationModel(m_Index);
    if(am->GetFlagDrawingLine())
      loPages->setCurrentWidget(ui->pageAnnotateLineActive);
    else if(am->GetAnnotationMode() == ANNOTATION_SELECT)
      loPages->setCurrentWidget(ui->pageAnnotateSelect);
    else
      loPages->setCurrentWidget(ui->pageDefault);
    }
  else
    {
    loPages->setCurrentWidget(ui->pageDefault);
    }
}

void SliceViewPanel::on_btnZoomToFit_clicked()
{
  m_GlobalUI->GetSliceCoordinator()->ResetViewToFitInOneWindow(m_Index);
}

void SliceViewPanel::TakeKeyboardFocusIfUnderMouse()
{
  if(m_RendererCanvas->isVisible() &&
     m_RendererCanvas->rect().contains(m_RendererCanvas->mapFromGlobal(QCursor::pos())))
    m_RendererCanvas->setFocus();
}

void SliceViewPanel::UpdateZoomMenu()
{
  // Only the targets that look different in this view can be picked, and the
  // one that the view shows now is checked
  bool have_main = m_GlobalUI->GetDriver()->IsMainImageLoaded();
  std::vector<ZoomFitTarget> targets;
  if(have_main)
    targets = m_SliceModel->GetDistinctFitTargets();

  const auto &shown = m_SliceModel->GetOptimalView(m_SliceModel->GetFitTarget());
  for(int t = 0; t < m_FitTargetActions.size(); t++)
    {
    bool distinct = std::find(targets.begin(), targets.end(), (ZoomFitTarget) t) != targets.end();
    m_FitTargetActions[t]->setEnabled(distinct);
    m_FitTargetActions[t]->setChecked(
          distinct && m_SliceModel->GetViewIsFit() &&
          m_SliceModel->GetOptimalView((ZoomFitTarget) t).SameInPlane(shown));
    }
  m_CenterViewAction->setEnabled(have_main);
}

void SliceViewPanel::onContextMenu()
{
  if(m_GlobalUI->GetGlobalState()->GetToolbarMode() == POLYGON_DRAWING_MODE)
    {
    QMenu *menu = NULL;
    switch(m_GlobalUI->GetPolygonDrawingModel(m_Index)->GetState())
      {
      case PolygonDrawingModel::DRAWING_STATE:
        menu = m_MenuPolyDrawing; break;
      case PolygonDrawingModel::EDITING_STATE:
        menu = m_MenuPolyEditing; break;
      case PolygonDrawingModel::INACTIVE_STATE:
        menu = m_MenuPolyInactive; break;
      }

    if(menu)
      {
      menu->popup(QCursor::pos());
      }
    }
}

void SliceViewPanel::on_btnExpand_clicked()
{
  // Get the layout applied when the button is pressed
  DisplayLayoutModel *dlm = m_GlobalUI->GetDisplayLayoutModel();
  DisplayLayoutModel::ViewPanelLayout layout =
      dlm->GetViewPanelExpandButtonActionModel(m_Index)->GetValue();

  // Apply this layout
  dlm->GetViewPanelLayoutModel()->SetValue(layout);
}

void SliceViewPanel::UpdateExpandViewButton()
{
  // Get the layout applied when the button is pressed
  DisplayLayoutModel *dlm = m_GlobalUI->GetDisplayLayoutModel();
  DisplayLayoutModel::ViewPanelLayout layout =
      dlm->GetViewPanelExpandButtonActionModel(m_Index)->GetValue();

  // Set the appropriate icon
  static const char* iconNames[] =
    { "fourviews", "axial", "coronal", "sagittal", "3d" };

  QString iconFile = QString(":/root/dl_%1.png").arg(iconNames[layout]);
  ui->btnExpand->setIcon(QIcon(iconFile));

  // Set the tooltip
  if(layout == DisplayLayoutModel::VIEW_ALL)
    {
    ui->btnExpand->setToolTip(tr("Restore the four-panel display configuration"));
    }
  else
    {
    ui->btnExpand->setToolTip(tr("Expand this view to occupy the entire window"));
    }

  // Also expand the tile/cascade button
  LayerLayout ll = dlm->GetSliceViewLayerLayoutModel()->GetValue();
  if(ll == LAYOUT_TILED)
    {
    ui->btnToggleLayout->setIcon(QIcon(":/root/layout_thumb_16.png"));
    }
  else if(ll == LAYOUT_STACKED)
    {
    ui->btnToggleLayout->setIcon(QIcon(":/root/layout_tile_16.png"));
    }
}


void SliceViewPanel::on_btnScreenshot_clicked()
{
  MainImageWindow *parent = findParentWidget<MainImageWindow>(this);
  parent->ExportScreenshot(m_Index);
}

void SliceViewPanel::on_btnToggleLayout_clicked()
{
  m_GlobalUI->GetDisplayLayoutModel()->ToggleSliceViewLayerLayout();
}

void SliceViewPanel::OnHoveredLayerChange(const EventBucket &eb)
{
  // Determine the position where to draw the button
  const SliceViewportLayout::SubViewport *vp = m_SliceModel->GetHoveredViewport();
  if(vp)
    {
    // Set up the location of the button
    int vppr = m_SliceModel->GetSizeReporter()->GetViewportPixelRatio();
    int x = (vp->pos[0] + vp->size[0]) / vppr - m_ContextToolButton->width();
    int y = (m_RendererCanvas->height() - 1) - (vp->pos[1] + vp->size[1]) / vppr;
    m_ContextToolButton->setVisible(true);
    m_ContextToolButton->move(x, y);

    // Set up the context menu on the button
    MainImageWindow *winmain = findParentWidget<MainImageWindow>(this);
    LayerInspectorDialog *inspector = winmain->GetLayerInspector();

    // Get the corresponding context menu
    QMenu *menu = inspector->GetLayerContextMenu(
                    m_SliceModel->GetDriver()->GetCurrentImageData()->FindLayer(
                      m_SliceModel->GetHoveredImageLayerId(), false, ALL_ROLES));

    // Show the menu
    m_ContextToolButton->setMenu(menu);
    m_ContextToolButton->setDown(false);
    }
  else
    {
    m_ContextToolButton->setVisible(false);
    m_ContextToolButton->setMenu(NULL);
    m_ContextToolButton->setDown(false);
    }
}







void SliceViewPanel::on_actionAnnotationAcceptLine_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->AcceptLine();
}

void SliceViewPanel::on_actionAnnotationClearLine_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->CancelLine();
}

void SliceViewPanel::on_actionAnnotationSelectAll_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->SelectAllOnSlice();
}

void SliceViewPanel::on_actionAnnotationDelete_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->DeleteSelectedOnSlice();
}

void SliceViewPanel::on_actionAnnotationNext_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->GoToNextAnnotation();
}

void SliceViewPanel::on_actionAnnotationPrevious_triggered()
{
  m_GlobalUI->GetAnnotationModel(m_Index)->GoToPreviousAnnotation();
}

void SliceViewPanel::on_actionAnnotationEdit_triggered()
{
  // Show the annotation editor
  AnnotationEditDialog *dialog = new AnnotationEditDialog(this);
  dialog->SetModel(m_GlobalUI->GetAnnotationModel(m_Index));
  dialog->show();
  dialog->activateWindow();
  dialog->raise();
}

