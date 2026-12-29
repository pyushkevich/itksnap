#include "PaintbrushToolPanel.h"
#include "DeepLearningSegmentationModel.h"
#include "ui_PaintbrushToolPanel.h"

#include "PaintbrushSettingsModel.h"
#include "MainImageWindow.h"
#include "SNAPQtCommon.h"
#include "PreferencesDialog.h"
#include "QtRadioButtonCoupling.h"
#include "QtCheckBoxCoupling.h"
#include "QtComboBoxCoupling.h"
#include "QtDoubleSpinBoxCoupling.h"
#include "QtSpinBoxCoupling.h"
#include "QtSliderCoupling.h"
#include "DeepLearningInfoDialog.h"
#include "DeepLearningSegmentationModel.h"
#include "GlobalUIModel.h"
#include "DeepLearningConnectionStatusCouplingTraits.h"

#include "QtProgressDelegate.h"

PaintbrushToolPanel::PaintbrushToolPanel(QWidget *parent) :
  SNAPComponent(parent),
  ui(new Ui::PaintbrushToolPanel)
{
  ui->setupUi(this);

  // Adjust the shortcuts for increase/decrease behavior
  ui->actionBrushIncrease->setShortcuts(
        ui->actionBrushIncrease->shortcuts() << QKeySequence('='));

  ui->actionBrushDecrease->setShortcuts(
        ui->actionBrushDecrease->shortcuts() << QKeySequence('_'));

  ui->actionGranularityIncrease->setShortcuts(
        ui->actionGranularityIncrease->shortcuts() << QKeySequence(Qt::META | Qt::Key_Equal) << QKeySequence(Qt::META | Qt::Key_Plus));

  ui->actionGranularityDecrease->setShortcuts(
        ui->actionGranularityDecrease->shortcuts() << QKeySequence(Qt::META | Qt::Key_Underscore) << QKeySequence(Qt::META | Qt::Key_Minus));

  ui->actionSmoothnessIncrease->setShortcuts(
        ui->actionSmoothnessIncrease->shortcuts() << QKeySequence(Qt::ALT | Qt::Key_Equal) << QKeySequence(Qt::ALT | Qt::Key_Plus));

  ui->actionSmoothnessDecrease->setShortcuts(
        ui->actionSmoothnessDecrease->shortcuts() << QKeySequence(Qt::ALT | Qt::Key_Underscore) << QKeySequence(Qt::ALT | Qt::Key_Minus));

  // Set up the info dialog
  m_DLInfoDialog = new DeepLearningInfoDialog(this);
  m_DLInfoDialog->setModal(true);
  QObject::connect(m_DLInfoDialog, &QDialog::finished,
                   this, &PaintbrushToolPanel::onDLInfoDialogFinished);

  addAction(ui->actionBrushIncrease);
  addAction(ui->actionBrushDecrease);
  addAction(ui->actionGranularityDecrease);
  addAction(ui->actionGranularityIncrease);
  addAction(ui->actionSmoothnessDecrease);
  addAction(ui->actionSmoothnessIncrease);
  addAction(ui->actionBrushStyle);
}

PaintbrushToolPanel::~PaintbrushToolPanel()
{
  delete ui;
}

void PaintbrushToolPanel::SetModel(PaintbrushSettingsModel *model)
{
  m_Model = model;

  // Couple the radio buttons
  std::map<PaintbrushShape, QAbstractButton *> rmap_shape{ { PAINTBRUSH_RECTANGULAR, ui->btnSquare },
                                                           { PAINTBRUSH_ROUND, ui->btnRound } };
  makeRadioGroupCoupling(ui->grpBrushShape, rmap_shape, m_Model->GetPaintbrushShapeModel());

  std::map<PaintbrushSmartMode, QAbstractButton *> rmap_smart_mode {
    { PAINTBRUSH_MANUAL, ui->btnManual },
    { PAINTBRUSH_WATERSHED, ui->btnWatershed },
    { PAINTBRUSH_DLS, ui->btnDeepLearning }
  };

  makeRadioGroupCoupling(ui->grpBrushMode, rmap_smart_mode, m_Model->GetPaintbrushSmartModeModel());

  // Couple the other controls
  makeCoupling(ui->chkVolumetric, model->GetVolumetricBrushModel());
  makeCoupling(ui->chkIsotropic, model->GetIsotropicBrushModel());
  makeCoupling(ui->chkChase, model->GetChaseCursorModel());

  makeCoupling(ui->inBrushSizeSlider, model->GetBrushSizeModel());
  makeCoupling(ui->inBrushSizeSpinbox, model->GetBrushSizeModel());

  // Couple the visibility of the adaptive widget
  makeWidgetVisibilityCoupling(ui->grpAdaptive, model->GetAdaptiveModeModel());
  makeWidgetVisibilityCoupling(ui->grpDeepLearning, model->GetDeepLearningModeModel());

  makeCoupling(ui->inGranularity, model->GetThresholdLevelModel());
  makeCoupling(ui->inSmoothness, model->GetSmoothingIterationsModel());

  activateOnFlag(ui->chkVolumetric, m_Model,
                 PaintbrushSettingsModel::UIF_VOLUMETRIC_OK);

  activateOnFlag(ui->btnWatershed, m_Model,
                 PaintbrushSettingsModel::UIF_ADAPTIVE_OK);

  // Deep learning interactions are along the slice axes of the image, so
  // they are not available in free rotation mode
  activateOnFlag(ui->btnDeepLearning, m_Model,
                 PaintbrushSettingsModel::UIF_DEEPLEARNING_OK);

  // Listen to changes in smart mode, to display a popup
  connectITK(m_Model->GetPaintbrushSmartModeModel(), ValueChangedEvent());

  // Connect with the deep learning model
  auto *dls = m_Model->GetParentModel()->GetDeepLearningSegmentationModel();
  makeCoupling(ui->outDLStatus, dls->GetServerStatusModel(), MiniConnectionStatusQLabelValueTraits());

  // The listing of DL models should be deactivated when there are no available models
  QtCouplingOptions opts_dl(QtCouplingOptions::DEACTIVATE_WHEN_INVALID);
  makeCoupling(ui->inDLPipeline, model->GetDeepLearningPipelineModel(), opts_dl);

  // There is nothing to tell about a model when there are none
  connectITK(model->GetDeepLearningPipelineModel(), ValueChangedEvent());
  updateAboutDLButton();

  MainImageWindow *winmain = findParentWidget<MainImageWindow>(this);

  auto *del = new QtProgressDelegate(winmain->GetProgressWidget(), winmain);
  dls->SetProgressDelegate(del);
}

void
PaintbrushToolPanel::updateAboutDLButton()
{
  std::string model_id;
  ui->btnAboutDL->setEnabled(m_Model->GetDeepLearningPipelineModel()->GetValueAndDomain(model_id, nullptr));
}

void
PaintbrushToolPanel::onModelUpdate(const EventBucket &bucket)
{
  if(bucket.HasEvent(ValueChangedEvent(), m_Model->GetDeepLearningPipelineModel()))
    updateAboutDLButton();

  if(bucket.HasEvent(ValueChangedEvent(), m_Model->GetPaintbrushSmartModeModel()))
  {
    if(m_Model->GetPaintbrushSmartModeModel()->GetValue() == PAINTBRUSH_DLS)
    {
      // Optionally, show the information dialog
      auto *dlm = m_Model->GetParentModel()->GetDeepLearningSegmentationModel();
      auto *ds = m_Model->GetParentModel()->GetGlobalDisplaySettings();
      if (dlm->GetServerStatus().status != dls_model::CONN_CONNECTED &&
          ds->GetFlagRemindDeepLearningExtensions())
      {
        m_DLInfoDialog->open();
      }
    }
  }
}

void PaintbrushToolPanel::on_actionBrushStyle_triggered()
{
  // Cycle square -> round -> adaptive -> AI -> square. The shape and the mode
  // buttons are in different groups, so the shape stays checked while the
  // adaptive or AI brush is on; we have to test the mode first, or we get
  // stuck on adaptive
  enum { SQUARE, ROUND, ADAPTIVE, AI, N_STYLES };
  int current = ui->btnDeepLearning->isChecked() ? AI
                : ui->btnWatershed->isChecked()  ? ADAPTIVE
                : ui->btnRound->isChecked()      ? ROUND
                                                 : SQUARE;

  // Skip the adaptive and AI brushes when their buttons are disabled. The AI
  // brush is also skipped without a server, since choosing it then opens the
  // dialog about the AI extensions
  auto *dls = m_Model->GetParentModel()->GetDeepLearningSegmentationModel();
  auto available = [&](int style) {
    if(style == ADAPTIVE)
      return ui->btnWatershed->isEnabled();
    if(style == AI)
      return ui->btnDeepLearning->isEnabled() &&
             dls->GetServerStatus().status == dls_model::CONN_CONNECTED;
    return true;
  };

  int next = current;
  do
    next = (next + 1) % N_STYLES;
  while(!available(next));

  switch(next)
    {
    case SQUARE:
      ui->btnManual->setChecked(true);
      ui->btnSquare->setChecked(true);
      break;
    case ROUND:
      ui->btnManual->setChecked(true);
      ui->btnRound->setChecked(true);
      break;
    case ADAPTIVE:
      ui->btnWatershed->setChecked(true);
      break;
    case AI:
      ui->btnDeepLearning->setChecked(true);
      break;
    }
}

void
PaintbrushToolPanel::on_btnConfigDL_clicked()
{
  MainImageWindow *winmain = findParentWidget<MainImageWindow>(this);
  winmain->GetPreferencesDialog()->ShowDialog();
  winmain->GetPreferencesDialog()->GoToPage(PreferencesDialog::DeepLearningServer);
}

void
PaintbrushToolPanel::on_btnAboutDL_clicked()
{
  // Show the information card of the model that the AI brush is using
  MainImageWindow *winmain = findParentWidget<MainImageWindow>(this);
  winmain->GetPreferencesDialog()->ShowDeepLearningModelCard(m_Model->GetEffectiveDeepLearningPipeline());
}

void
PaintbrushToolPanel::onDLInfoDialogFinished(int result)
{
  if(result == QDialog::Accepted)
    on_btnConfigDL_clicked();
  if(m_DLInfoDialog->isDoNotShowAgainChecked())
  {
    m_Model->GetParentModel()
      ->GetGlobalDisplaySettings()
      ->GetFlagRemindDeepLearningExtensionsModel()
      ->SetValue(false);
  }
}
