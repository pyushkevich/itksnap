#ifndef SLICEVIEWPANEL_H
#define SLICEVIEWPANEL_H

#include <SNAPComponent.h>
#include <GlobalState.h>

class QMenu;
class QtInteractionDelegateWidget;
class SnakeModeRenderer;
class SliceWindowDecorationRenderer;
class DeformationGridRenderer;
class GenericSliceModel;
class QCursor;
class QToolButton;

class SliceWindowDecorationRenderer;

class SliceInteractionEventFilter;

class SliceRendererDelegate;
class GenericSliceRenderer;
class CrosshairsRenderer;
class PolygonDrawingRenderer;
class PaintbrushRenderer;
class AnnotationRenderer;
class DeformationGridRenderer;
class SnakeModeRenderer;
class SnakeROIRenderer;
class RegistrationRenderer;
class QtViewportReporter;
class SliceViewDelegateChain;

namespace Ui {
    class SliceViewPanel;
}

class SliceViewPanel : public SNAPComponent
{
  Q_OBJECT

public:
  explicit SliceViewPanel(QWidget *parent = 0);
  ~SliceViewPanel();

  // Register the data model with this widget
  void Initialize(GlobalUIModel *model, unsigned int index);

  // Get the index of this panel
  irisGetMacro(Index, unsigned int)

  // Save screenshot to file
  void SaveScreenshot(const std::string &filename);

  // Give the slice view keyboard focus if the mouse is over it. Normally this
  // happens when the mouse enters the view, but not when the view appears under
  // a mouse that does not move (e.g., when an image is opened)
  void TakeKeyboardFocusIfUnderMouse();

protected:
  void contextMenuEvent(QContextMenuEvent *ev) override;
  void keyPressEvent(QKeyEvent *ev) override;

private slots:
  void on_actionAnnotationEdit_triggered();

private slots:
  void on_btnZoomToFit_clicked();

  // Update the menu of the zoom to fit button before it is shown
  void UpdateZoomMenu();

  void onModelUpdate(const EventBucket &eb) override;

  void OnToolbarModeChange();

  // Ask for the text of the text annotation that was just drawn
  void PromptForAnnotationText();

  // Paint the polygon into the segmentation, and show the warnings
  void AcceptPolygon();

  void onContextMenu();

  void on_btnExpand_clicked();

  void on_btnScreenshot_clicked();

  void on_btnToggleLayout_clicked();

  void OnHoveredLayerChange(const EventBucket &eb);

  void on_actionAnnotationAcceptLine_triggered();

  void on_actionAnnotationClearLine_triggered();

  void on_actionAnnotationSelectAll_triggered();

  void on_actionAnnotationDelete_triggered();

  void on_actionAnnotationNext_triggered();

  void on_actionAnnotationPrevious_triggered();

private:
  Ui::SliceViewPanel *ui;

  // Popup menus used for polygon operations
  QMenu *m_MenuPolyInactive, *m_MenuPolyEditing, *m_MenuPolyDrawing;

  // Items of the zoom to fit menu: one for each fit target (indexed by
  // ZoomFitTarget), and the one that centers this view on the cursor
  QList<QAction *> m_FitTargetActions;
  QAction *m_CenterViewAction = nullptr;

  // Global UI pointer
  GlobalUIModel *m_GlobalUI;

  // Slice model
  GenericSliceModel *m_SliceModel;

  // Custom cursor for drawing operations
  QCursor *m_DrawingCrosshairCursor;

  // Context menu tool button
  QToolButton *m_ContextToolButton;

  // Main renderer - owns this
  SmartPtr<GenericSliceRenderer> m_Renderer;

  // Canvas on which we are rendering
  QWidget *m_RendererCanvas;

  // Collection of interaction modes
  SliceViewDelegateChain *m_DelegateChain;

  // A size reporter for the area being painted by the renderers
  SmartPtr<QtViewportReporter> m_ViewportReporter;

  // Index of the panel
  unsigned int m_Index;
  void SetActiveMode(QWidget *mode, bool clearChildren = true);

  /** Update the expand view / contract view button based on the state */
  void UpdateExpandViewButton();

};

#endif // SLICEVIEWPANEL_H
