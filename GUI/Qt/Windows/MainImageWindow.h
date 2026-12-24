/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: Filename.cxx,v $
  Language:  C++
  Date:      $Date: 2010/10/18 11:25:44 $
  Version:   $Revision: 1.12 $
  Copyright (c) 2011 Paul A. Yushkevich

  This file is part of ITK-SNAP

  ITK-SNAP is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.

=========================================================================*/

#ifndef MAINIMAGEWINDOW_H
#define MAINIMAGEWINDOW_H

#include <QMainWindow>
#include "GlobalState.h"
#include "SNAPCommon.h"

class SliceViewPanel;
class WindowTitleElider;
class GlobalUIModel;
class QDockWidget;
class SnakeWizardPanel;
class EventBucket;
class QModelIndex;
class QProgressDialog;
class AboutDialog;
class ShortcutsWindow;
class QStackedWidget;

class LabelEditorDialog;
class LayerInspectorDialog;
class QtDLSObjectChoiceDelegate;
class QtProgressReporterDelegate;
class ReorientImageDialog;
class RegistrationDialog;
class DropActionDialog;
class MainControlPanel;
class StatisticsDialog;
class QActionGroup;
class PreferencesDialog;
class InterpolateLabelsDialog;
class SmoothLabelsDialog;
class ImageIOWizard;
class ImageIOWizardModel;
class DistributedSegmentationDialog;

class ProgressReportWidget;

class QTimer;

class SplashPanel;

#include <QDebug>

namespace Ui {
class MainImageWindow;
}

class MainImageWindow : public QMainWindow
{
  Q_OBJECT

public:
  explicit MainImageWindow(QWidget *parent = 0);
  ~MainImageWindow();

  SliceViewPanel *GetSlicePanel(unsigned int i);

  // Initialize with a model
  void Initialize(GlobalUIModel *model);

  // Show the window for the first time
  void ShowFirstTime();

  // Get model
  irisGetMacro(Model, GlobalUIModel *)

  // Initiate active contour segmentation
  void OpenSnakeWizard();

  /*
   * Load a drag-n-dropped file or file opened through the OS URL mechanism.
   * @p dragged_to_window specifies whether the file was actually dragged to
   * this window or opened via MacOS open command or Windows URL
   * (invokable so that GUI tests can call it)
   */
  Q_INVOKABLE void LoadDroppedFile(QString file, bool dragged_to_window);

  // Export a screenshot from one of the panels
  void ExportScreenshot(int panelIndex);

  // Export a screenshot series from one of the panels
  void ExportScreenshotSeries(AnatomicalDirection direction);

  // Export a slice from one of the panels
  void ExportSlice(AnatomicalDirection direction);

  // Handle drag and drop
  void dragEnterEvent(QDragEnterEvent *event);
  void dropEvent(QDropEvent *event);

  // Handle main window being closed
  void closeEvent(QCloseEvent *);

  bool event(QEvent *event);

  // Get the action group for the main tool
  QActionGroup *GetMainToolActionGroup();

  // Get the action group for the 3D tool
  QActionGroup *Get3DToolActionGroup();

  // Get the layer inspector
  LayerInspectorDialog *GetLayerInspector();

  // Get the preferences dialog
  PreferencesDialog *GetPreferencesDialog() const;

  /** Check for updates (automatically at regular periods) */
  void UpdateAutoCheck();

  /** Remind user of layout preference setting */
  void RemindLayoutPreference();

  // Save the segmentation (interactively or not). Return true if save was
  // successful
  bool SaveSegmentation(bool interactive, bool currentTPOnly = false);

  /** Save the project (interactively or not) */
  bool SaveWorkspace(bool interactive);

  /** The progress widget shown over the main window, for reporting the
   * progress of operations that do not block the user interface (such as
   * deep learning interactions) */
  ProgressReportWidget *GetProgressWidget() const { return m_ProgressFader; }

public slots:

  void LoadRecentActionTriggered();
  void LoadRecentOverlayActionTriggered();
  void LoadRecentSegmentationActionTriggered();
  void LoadAnotherRecentSegmentationActionTriggered();
  void LoadRecentProjectActionTriggered();
  void LoadAnotherDicomActionTriggered();
  void LoadRecentLabelDefinitionsTriggered();

  void AdjustMarginsForDocks();
  void onModelUpdate(const EventBucket &b);

  void externalStyleSheetFileChanged(const QString &file);


  // Load image without interaction (used for recent/drop action).
  void LoadMainImage(const QString &file);

  // Load project without interaction (used for recent/drop action)
  void LoadProject(const QString &file);

  // Load project in a new ITK-SNAP window
  void LoadProjectInNewInstance(const QString &file);


private slots:

  void onActiveChanged();

  // A link on the Getting Started page was clicked
  void on_brsGettingStarted_anchorClicked(const QUrl &url);

  void on_actionQuit_triggered();

  void on_actionLoad_from_Image_triggered();

  void on_actionImage_Contrast_triggered();

  void on_actionLabel_Editor_triggered();

  void onRightDockDialogFinished();

  void on_actionUnload_All_triggered();

  void on_actionReorient_Image_triggered();

  void on_actionZoomToFitInAllViews_triggered();

  void on_actionZoomIn_triggered();

  void on_actionZoomOut_triggered();

  void on_actionCenter_on_Cursor_triggered();

  void on_actionCursorBack_triggered();

  void on_actionCursorForward_triggered();

  void on_actionCursorReset_triggered();

  void on_actionResetView_triggered();

  void on_actionUndo_triggered();

  void on_actionRedo_triggered();

  void on_actionOpenMain_triggered();

  void on_actionAdd_Overlay_triggered();

  void on_actionAddMesh_triggered();

  void on_actionAddMeshSeries_triggered();

  void on_actionSSAxial_triggered();

  void on_actionSSCoronal_triggered();

  void on_actionSSSagittal_triggered();

  void on_actionSegmentationIncreaseOpacity_triggered();

  void on_actionSegmentationDecreaseOpacity_triggered();

  void on_actionSegmentationToggle_triggered();

  void on_actionLoadLabels_triggered();

  void on_actionSaveLabels_triggered();

  void on_actionVolumesAndStatistics_triggered();

  void on_actionSaveSegmentation_triggered();

  void on_actionSaveSegmentationAs_triggered();

  void on_actionSaveTimePointSegmentation_triggered();


  void on_actionOverlayVisibilityToggleAll_triggered();

  void on_actionOverlayVisibilityIncreaseAll_triggered();

  void on_actionOverlayVisibilityDecreaseAll_triggered();

  void on_actionLayerInspector_triggered();

  void on_actionAbout_triggered();

  void on_actionColor_Map_Editor_triggered();

  void on_actionImage_Information_triggered();

  void on_actionUnload_Last_Overlay_triggered();

  void on_actionClear_triggered();

  void on_actionSave_as_Mesh_triggered();

  void on_actionSaveMain_triggered();

  void on_actionSaveSpeed_triggered();

  void on_actionSaveLevelSet_triggered();

  void on_actionSaveMainROI_triggered();

  virtual QSize sizeHint() const;

  void on_actionPreferences_triggered();

  void on_actionOpenWorkspace_triggered();

  void on_actionSaveWorkspace_triggered();

  void on_actionSaveWorkspaceAs_triggered();

  void on_actionExportWorkspace_triggered();

  void UpdateMainLayout();

  void UpdateCanvasDimensions();

  void onAnimationTimeout();

  void on4DReplayTimeout();

  void on_actionExportAxial_triggered();

  void on_actionExportCoronal_triggered();

  void on_actionExportSagittal_triggered();

  void on_actionSSSeriesAxial_triggered();

  void on_actionSSSeriesCoronal_triggered();

  void on_actionSSSeriesSagittal_triggered();

  void on_actionForegroundLabelPrev_triggered();

  void on_actionForegroundLabelNext_triggered();

  void on_actionBackgroundLabelPrev_triggered();

  void on_actionBackgroundLabelNext_triggered();

  void on_actionToggle_All_Annotations_triggered();

  void on_actionToggle_Crosshair_triggered();

  void on_actionAnnotation_Preferences_triggered();

  void on_actionAutoContrastGlobal_triggered();

  void on_actionResetContrastGlobal_triggered();

  void on_actionZoom_to_100_triggered();

  void on_actionZoom_to_200_triggered();

  void on_actionZoom_to_400_triggered();

  void on_actionCheck_for_Updates_triggered();

  void on_actionLanguage_triggered();

  void on_actionShortcuts_triggered();
  void on_actionDocumentation_Home_triggered();

  void on_actionNew_ITK_SNAP_Window_triggered();

  void onWindowMenuAboutToShow();

  void on_actionUnload_All_Overlays_triggered();

  void on_actionToggleLayerLayout_triggered();

  void on_actionActivateNextLayer_triggered();

  void on_actionActivatePreviousLayer_triggered();

  void on_actionInterpolate_Labels_triggered();

  void on_actionSmooth_Labels_triggered();

  void on_actionRegistration_triggered();

  void on_actionClose_Window_triggered();

  void onRightDockCurrentChanged(int);

  void on_actionMainControlPanel_triggered();

  void on_actionActivateNextSegmentationLayer_triggered();

  void on_actionActivatePreviousSegmentationLayer_triggered();

  void on_actionAddSegmentation_New_triggered();

  void on_actionAddSegmentation_Open_triggered();

  void on_actionClearActive_triggered();

  void on_actionInstallCLI_triggered();

  void on_actionDSS_triggered();

  void on_actionNext_Display_Layout_triggered();

  void on_actionToggle_Volume_Rendering_triggered();

  void on_actionToggle_4D_Replay_triggered();

  void on_actionSwitch_Foreground_Background_Labels_triggered();

  void on_actionContinuous_Update_triggered();

  void on_actionResetLabels_triggered();

  void on_actionReloadSegmentation_triggered();

  void on_actionFree_Rotation_Mode_triggered();

  void onIPCDrop();

protected:

  // bool eventFilter(QObject *obj, QEvent *event);

  // Change event (for tracking active / non-active window, and dark mode)
  virtual void changeEvent(QEvent *);

  // Pick the light or dark versions of icons that need them, depending on
  // whether the palette is light or dark. Called when the palette changes
  void UpdateIconsForColorScheme();

private:

  void CreateRecentMenu(QMenu *submenu,
                        const char *history_category,
                        bool use_global_history,
                        int max_items, const char *slot,
                        bool use_shortcut = false, int shortcut_modifier = 0);

  void UpdateRecentMenu();
  void UpdateWindowTitle();
  void UpdateProjectMenuItems();
  void UpdateRecentProjectsMenu();
  void UpdateLayerLayoutActions();
  void UpdateSelectedLayerActions();
  void UpdateDICOMContentsMenu();
  void UpdateViewPanelVisibility();

  // Raise a dialog (equivalent to calling show, raise, activateWindow)
  void RaiseDialog(QDialog *dialog);

  // Check for updates (quietly or loudly)
  void DoUpdateCheck(bool quiet);

  // Hookup check
  void HookupShortcutToAction(const QKeySequence &ks, QAction *action);
  void HookupSecondaryShortcutToAction(const QKeySequence &ks, QAction *action);

  // Common method for loading recent segmentations (either open or add)
  void LoadRecentSegmentation(QString file, bool additive);

  // Common method for loading label definitions
  void LoadLabelDefinitions(QString file);

  // Update 4D Replay Timer and Interval
  void Update4DReplay();

  // Say what was picked by clicking on a label in a slice view
  void ShowLabelPickedMessage();

  // For convenience, an array of the four panels (3 slice/1 3D)
  QWidget *m_ViewPanels[4];

  // Left and right docks
  QDockWidget *m_DockLeft, *m_DockRight;

  // A stack widget for the right dock
  QStackedWidget *m_RightDockStack;

  // Size before the right dock is shown
  QSize m_SizeWithoutRightDock;

  // Progress dialog
  QProgressDialog *m_Progress;

  // New progress reporter widget
  ProgressReportWidget *m_ProgressFader;

  // IRIS main toolbox (in left dock)
  MainControlPanel *m_ControlPanel;

  friend class QtScriptTest1;

  // SNAP wizard panel (in right dock)
  SnakeWizardPanel *m_SnakeWizard;

  Ui::MainImageWindow *ui;

  GlobalUIModel *m_Model;

  LabelEditorDialog *m_LabelEditor;

  LayerInspectorDialog *m_LayerInspector;

  ReorientImageDialog *m_ReorientImageDialog;

  DropActionDialog *m_DropDialog;

  // Sets the window title, with long filenames elided to fit
  WindowTitleElider *m_TitleElider;

  QtProgressReporterDelegate *m_ProgressReporterDelegate;

  // Asks the AI brush's add-or-new question (#217)
  QtDLSObjectChoiceDelegate *m_DLSObjectChoiceDelegate = nullptr;

  SplashPanel *m_SplashPanel;

  AboutDialog *m_AboutDialog;

  // The shortcuts window is made the first time it is shown
  ShortcutsWindow *m_ShortcutsWindow = nullptr;

  StatisticsDialog *m_StatisticsDialog;

  PreferencesDialog *m_PreferencesDialog;

  InterpolateLabelsDialog *m_InterpolateLabelsDialog;

  SmoothLabelsDialog *m_SmoothLabelsDialog;

  RegistrationDialog *m_RegistrationDialog;

  DistributedSegmentationDialog *m_DSSDialog;

  QTimer *m_4DReplayTimer;
  bool m_Is4DReplayOn = false;
  int m_Crnt4DReplayInteval = 50;

  // An image sent by another ITK-SNAP is waiting to be opened (see onIPCDrop)
  bool m_IPCDropDeferred = false;

  // A timer used to animate components
  QTimer *m_AnimateTimer;
};



#endif // MAINIMAGEWINDOW_H
