#ifndef DEEPLEARNINGSERVERPANEL_H
#define DEEPLEARNINGSERVERPANEL_H

#include "DeepLearningSegmentationModel.h"
#include "SNAPComponent.h"
#include <QWidget>
#include <QThread>
#include <QFutureWatcher>
#include "SSHTunnel.h"

namespace Ui
{
class DeepLearningServerPanel;
}

class DeepLearningServerEditor;
class SSHTunnelWorkerThread;
class QtLocalDeepLearningServerDelegate;

class DeepLearningServerPanel : public SNAPComponent
{
  Q_OBJECT

public:
  explicit DeepLearningServerPanel(QWidget *parent = nullptr);
  ~DeepLearningServerPanel();

  void SetModel(DeepLearningSegmentationModel *model);

  /** Go to the tab with the server and its status */
  void ShowServerTab();

  /**
   * Go to the tab with the models and show the information card of a model.
   * With an empty id, the model that the tab was showing stays
   */
  void ShowModelCard(const std::string &model_id);

  // Handle show event - activate
  void showEvent(QShowEvent *event) override;

private slots:
  virtual void onModelUpdate(const EventBucket &bucket) override;

  /**
   * Reset the existing server connection or start a new connection. This will
   * launch the SSH tunnel if needed and it will start checking connection
   * status at regular intervals. Should be called when the user changes the
   * server or when the user first needs to connect.
   */
  void resetConnection();
  void checkServerStatus();

  /** Enable the tab with the models when the server has models to show */
  void updateModelsTab();
  void updateServerStatus();

  void onSSHTunnelCreated(int local_port);

  void onSSHTunnelCreationFailed(const QString &error);

  void onSSHTunnelDestroyed(QObject *obj);

  void onServerEditorFinished(int accepted);

  void on_btnNew_clicked();

  void on_btnEdit_clicked();

  void on_btnDelete_clicked();

  void on_btnReconnect_clicked();

signals:

  void launchSSHTunnel();

private:
  Ui::DeepLearningServerPanel *ui;
  DeepLearningSegmentationModel *m_Model;

  SmartPtr<DeepLearningServerPropertiesModel> m_CurrentEditorModel;
  bool m_IsNewServer;
  DeepLearningServerEditor *m_Editor = nullptr;
  QDialog *m_EditorDialog = nullptr;

  // How often to perform a status check
  constexpr static unsigned int STATUS_CHECK_INIT_DELAY_MS=500, STATUS_CHECK_FREQUENCY_MS=10000;
  QTimer *m_StatusCheckTimer;

  // Status check that is running on a worker thread, if any. Only one runs at
  // a time; a check requested meanwhile is run when it finishes
  QFutureWatcher<DeepLearningSegmentationModel::StatusCheck> *m_StatusCheckWatcher = nullptr;
  bool m_StatusCheckPending = false;

  // Delegate that handles starting system process
  QtLocalDeepLearningServerDelegate *m_LocalDeepLearningServerDelegate;


  SSHTunnelWorkerThread *m_SSHTunnelWorkerThread = nullptr;
  void setupSSHTunnel();
  void removeSSHTunnel();
  void                   ShowEditorDialog();
};

#endif // DEEPLEARNINGSERVERPANEL_H
