#include "DeepLearningServerPanel.h"
#include "DeepLearningServerEditor.h"
#include "ui_DeepLearningServerPanel.h"

#include "QtComboBoxCoupling.h"
#include "QtAbstractButtonCoupling.h"
#include "QtLabelCoupling.h"
#include "QtWidgetActivator.h"
#include "QtLocalDeepLearningServerDelegate.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include <QtConcurrent>
#include <QtCore>

#include <QTcpSocket>
#include <QTcpServer>
#include <SSHTunnel.h>
#include <libssh/libssh.h>
#include "SSHTunnelWorkerThread.h"
#include <QMessageBox>
#include <QInputDialog>
#include <QShowEvent>
#include <QFont>
#include <QPixmap>
#include <QPainter>
#include <QPaintDevice>
#include "DeepLearningConnectionStatusCouplingTraits.h"

/**
 * Traits for mapping status codes to a label
 */
template<>
class DefaultWidgetValueTraits<dls_model::ConnectionStatus, QLabel>
  : public WidgetValueTraitsBase<dls_model::ConnectionStatus, QLabel *>
{
public:
  typedef dls_model::ConnectionStatus TAtomic;

  virtual TAtomic GetValue(QLabel *w)
  {
    return dls_model::ConnectionStatus();
  }

  virtual void SetValue(QLabel *w, const TAtomic &value)
  {
    QString color, text;
    std::tie(color, text) = GetDLSConnectionStatusColorAndText(value);
    w->setText(text);
    w->setStyleSheet(QString("color: %1; font-weight: bold;").arg(color));
  }
};

/**
 * Traits for showing a web address in a label as a link that can be clicked
 */
class LinkQLabelValueTraits : public WidgetValueTraitsBase<std::string, QLabel *>
{
public:
  virtual std::string GetValue(QLabel *w) { return std::string(); }

  virtual void SetValue(QLabel *w, const std::string &value)
  {
    QString url = from_utf8(value).toHtmlEscaped();
    w->setText(QString("<a href=\"%1\">%1</a>").arg(url));
  }

  virtual void SetValueToNull(QLabel *w) { w->setText(""); }
};

/**
 * Traits for listing the kinds of prompts a model takes ("point,scribble")
 * in a label, in the user's language
 */
class PromptListQLabelValueTraits : public WidgetValueTraitsBase<std::string, QLabel *>
{
public:
  virtual std::string GetValue(QLabel *w) { return std::string(); }

  virtual void SetValue(QLabel *w, const std::string &value)
  {
    QStringList names;
    for(const QString &prompt : from_utf8(value).split(',', Qt::SkipEmptyParts))
    {
      if(prompt == "point")
        names << DeepLearningServerPanel::tr("Point");
      else if(prompt == "scribble")
        names << DeepLearningServerPanel::tr("Scribble");
      else if(prompt == "lasso")
        names << DeepLearningServerPanel::tr("Lasso");
      else
        names << prompt;
    }
    w->setText(names.join(", "));
  }

  virtual void SetValueToNull(QLabel *w) { w->setText(""); }
};

class DeepLearningServerPropertiesDescriptionTraits
{
public:
  using Value = SmartPtr<DeepLearningServerPropertiesModel>;
  static QString GetText(int row, const Value &m)
  {
    return QString::fromStdString(m->GetDisplayName());
  }

  static QIcon GetIcon(int row, const Value &m)
  {
    return QIcon::fromTheme(m->GetRemoteConnection() ? ":/root/icons8_cloud_connection_16.png" : ":/root/icons8_local_computer_16.png");
  }

  static QVariant GetIconSignature(int, const Value &)
  {
    return QVariant(0);
  }
};

template <>
class DefaultComboBoxRowTraits<int, DeepLearningServerPropertiesDescriptionTraits::Value>
  : public TextAndIconComboBoxRowTraits<int, DeepLearningServerPropertiesDescriptionTraits::Value, DeepLearningServerPropertiesDescriptionTraits>
{
};


DeepLearningServerPanel::DeepLearningServerPanel(QWidget *parent)
  : SNAPComponent(parent)
  , ui(new Ui::DeepLearningServerPanel)
{
  ui->setupUi(this);

  m_LocalDeepLearningServerDelegate = new QtLocalDeepLearningServerDelegate(this, ui->txtEditServerLog);

  // Update check timer
  m_StatusCheckTimer = new QTimer(this);
  connect(m_StatusCheckTimer, &QTimer::timeout, this, &DeepLearningServerPanel::checkServerStatus);

}

DeepLearningServerPanel::~DeepLearningServerPanel()
{
  m_StatusCheckTimer->stop();

  // A status check still running uses the model, which may be deleted soon
  // after this panel (at application exit). Wait for it; this is bounded by
  // the connection timeout.
  if (m_StatusCheckWatcher)
  {
    disconnect(m_StatusCheckWatcher, nullptr, this, nullptr);
    m_StatusCheckWatcher->waitForFinished();
  }

  delete ui;
  removeSSHTunnel();
}


void
DeepLearningServerPanel::SetModel(DeepLearningSegmentationModel *model)
{
  m_Model = model;

  makeCoupling(ui->inActiveServer, m_Model->GetServerModel());
  makeCoupling(ui->lblStatus, m_Model->GetServerStatusModel());

  // The models of the server and the information card of the one selected.
  // The list is deactivated when there are no models (e.g., not connected),
  // and what the server doesn't tell us about a model is left blank
  QtCouplingOptions opts_models(QtCouplingOptions::DEACTIVATE_WHEN_INVALID);
  makeCoupling(ui->inModelCard, m_Model->GetModelCardIdModel(), opts_models);
  makeCoupling(ui->outModelVersion, m_Model->GetModelCardVersionModel());
  makeCoupling(ui->outModelPrompts, m_Model->GetModelCardPromptsModel(), PromptListQLabelValueTraits());
  makeCoupling(ui->outModelURL, m_Model->GetModelCardURLModel(), LinkQLabelValueTraits());
  makeCoupling(ui->outModelLicense, m_Model->GetModelCardLicenseModel());
  makeCoupling(ui->outModelCitation, m_Model->GetModelCardCitationModel());

  // The tab with the models is only there to use when there are models,
  // i.e., when the server is connected
  connectITK(m_Model->GetModelCardIdModel(), ValueChangedEvent());
  updateModelsTab();

  makeWidgetVisibilityCoupling(ui->btnEdit, m_Model->GetIsServerConfiguredModel());
  makeWidgetVisibilityCoupling(ui->btnDelete, m_Model->GetIsServerConfiguredModel());

  // Assign our delegate to the model
  // Delegate for running itksnap_dls locally
  m_Model->SetLocalServerDelegate(m_LocalDeepLearningServerDelegate);



  // Listen for server changes
  LatentITKEventNotifier::connect(m_Model,
                                  DeepLearningSegmentationModel::ServerChangeEvent(),
                                  this,
                                  SLOT(onModelUpdate(const EventBucket &)));

  // In principle, this is when we should launch resetConnection, but since this may
  // start nagging the user with error messages and what not, it is better to wait
  // until the user has interacted with the AI-based paintbrush. So instead, we should
  // get the model to invoke its ServerChangeEvent when either this dialog is shown or
  // when the AI panel is shown.
  if(this->isVisible())
    m_Model->SetIsActive(true);

  if(m_Model->GetServer() >= 0 && m_Model->GetIsActive())
    resetConnection();

  // Set up the timer
  m_StatusCheckTimer->start(STATUS_CHECK_INIT_DELAY_MS);
}

void
DeepLearningServerPanel::ShowServerTab()
{
  ui->tabWidgetDL->setCurrentWidget(ui->tabServer);
}

void
DeepLearningServerPanel::ShowModelCard(const std::string &model_id)
{
  if(m_Model && !model_id.empty())
    m_Model->SetModelCardId(model_id);
  if(ui->tabWidgetDL->isTabEnabled(ui->tabWidgetDL->indexOf(ui->tabModels)))
    ui->tabWidgetDL->setCurrentWidget(ui->tabModels);
}

void
DeepLearningServerPanel::updateModelsTab()
{
  // Qt goes to another tab by itself if this one is showing when disabled
  std::string model_id;
  bool have_models = m_Model->GetModelCardIdModel()->GetValueAndDomain(model_id, nullptr);
  ui->tabWidgetDL->setTabEnabled(ui->tabWidgetDL->indexOf(ui->tabModels), have_models);
}

void
DeepLearningServerPanel::showEvent(QShowEvent *event)
{
  m_Model->SetIsActive(true);
}

void
DeepLearningServerPanel::removeSSHTunnel()
{
  if(m_SSHTunnelWorkerThread)
  {
    m_SSHTunnelWorkerThread->terminate();
    m_SSHTunnelWorkerThread = nullptr;
  }
}

void
DeepLearningServerPanel::setupSSHTunnel()
{
  removeSSHTunnel();

  // Create a new tunnel worker
  auto *p = m_Model->GetServerProperties();
  m_SSHTunnelWorkerThread =
    new SSHTunnelWorkerThread(nullptr,
                              QString::fromStdString(p->GetHostname()),
                              p->GetPort(),
                              QString::fromStdString(p->GetSSHUsername()),
                              QString::fromStdString(p->GetSSHPrivateKeyFile()),
                              m_Model->GetParentModel()->GetDriver()->GetSSHAuthDelegate());

  // Listen to events on the thread
  connect(m_SSHTunnelWorkerThread, &QThread::finished, m_SSHTunnelWorkerThread, &QObject::deleteLater);
  connect(m_SSHTunnelWorkerThread, &QObject::destroyed, this, &DeepLearningServerPanel::onSSHTunnelDestroyed);
  connect(m_SSHTunnelWorkerThread, &SSHTunnelWorkerThread::tunnelError, this, &DeepLearningServerPanel::onSSHTunnelCreationFailed);
  connect(m_SSHTunnelWorkerThread, &SSHTunnelWorkerThread::tunnelReady, this, &DeepLearningServerPanel::onSSHTunnelCreated);

  // The status is now "establishing tunnel"
  m_Model->SetTunnelStatus(dls_model::TunnelStatus(dls_model::TUNNEL_ESTABLISHING));

  // Start the thread - this means that the server will start connecting
  qDebug() << "Starting SSH tunnel thread for " << p->GetHostname() << " port " << p->GetPort();
  m_SSHTunnelWorkerThread->start();
}

void DeepLearningServerPanel::onSSHTunnelCreated(int localPort)
{
  // Set the proxy port
  std::ostringstream oss;
  oss << "http://localhost:" << localPort;
  m_Model->SetProxyURL(oss.str());

  // Status is now connecting
  m_Model->SetTunnelStatus(dls_model::TunnelStatus(dls_model::TUNNEL_CREATED));
  this->checkServerStatus();
}

void DeepLearningServerPanel::onSSHTunnelCreationFailed(const QString &error)
{
  // Let user know that the tunnel failed
  // QMessageBox::warning(
  //  this, "Failed to create tunnel", QString("Failed to create tunnel: %1").arg(error));

  // Set the proxy URL to none
  m_Model->SetProxyURL(std::string());

  // Pass the error to the panel
  m_Model->SetTunnelStatus(dls_model::TunnelStatus(dls_model::TUNNEL_FAILED, error.toStdString()));
}

void
DeepLearningServerPanel::onSSHTunnelDestroyed(QObject *obj)
{
  if(obj == m_SSHTunnelWorkerThread)
    m_SSHTunnelWorkerThread = nullptr;
}

void
DeepLearningServerPanel::onModelUpdate(const EventBucket &bucket)
{
  if(bucket.HasEvent(ValueChangedEvent(), m_Model->GetModelCardIdModel()))
    updateModelsTab();

  if(bucket.HasEvent(DeepLearningSegmentationModel::ServerChangeEvent()))
  {
    // The server has changed. We should launch a separate job to connect to the
    // server, get the list of services, and update the status.
    resetConnection();
  }
}

void
DeepLearningServerPanel::resetConnection()
{
  if(!m_Model || !m_Model->GetIsActive())
    return;

  // Reset the server status
  m_Model->ResetConnection();

  // Start the local server if needed.
  m_Model->StartLocalServerIfNeeded();

  if(m_Model->GetIsServerConfigured() && m_Model->GetServerProperties()->GetUseSSHTunnel())
  {
    setupSSHTunnel();
  }
  else
  {
    removeSSHTunnel();
    checkServerStatus();
  }
}

void DeepLearningServerPanel::checkServerStatus()
{
  // Stop the timer if active
  if(m_StatusCheckTimer->isActive())
    m_StatusCheckTimer->stop();

  // If there is no server to connect to, then just exit
  if (!m_Model->GetIsServerConfigured() ||
      m_Model->GetServerProperties()->GetUseSSHTunnel() && m_Model->GetProxyURL().empty())
    return;

  // Only one check runs at a time. If one is still running (e.g., waiting on a
  // network timeout), run another as soon as it finishes, since the server
  // may have changed in the meantime
  if (m_StatusCheckWatcher)
  {
    m_StatusCheckPending = true;
    return;
  }
  m_StatusCheckPending = false;

  // Launch a separate job to connect to the server, get the list of services,
  // and update the status. The job gets a copy of everything it needs to know
  // about the server, and does not use the panel.
  using StatusCheck = DeepLearningSegmentationModel::StatusCheck;
  DeepLearningSegmentationModel *model = m_Model;
  auto request = m_Model->GetStatusCheckRequest();
  QFuture<StatusCheck> future =
    QtConcurrent::run([model, request]() -> StatusCheck { return model->AsyncCheckStatus(request); });

  m_StatusCheckWatcher = new QFutureWatcher<StatusCheck>(this);
  connect(m_StatusCheckWatcher, SIGNAL(finished()), this, SLOT(updateServerStatus()));
  m_StatusCheckWatcher->setFuture(future);
}

void DeepLearningServerPanel::updateServerStatus()
{
  if (!m_StatusCheckWatcher)
    return;

  // Results for a server that is no longer selected are ignored by the model
  m_Model->ApplyStatusCheckResponse(m_StatusCheckWatcher->result());
  m_StatusCheckWatcher->deleteLater();
  m_StatusCheckWatcher = nullptr;

  // Run a check that was requested while this one was running, otherwise
  // schedule the next periodic check
  if (m_StatusCheckPending)
    checkServerStatus();
  else
    m_StatusCheckTimer->start(STATUS_CHECK_FREQUENCY_MS);
}



void
DeepLearningServerPanel::onServerEditorFinished(int accepted)
{
  if(accepted)
  {
    m_Model->UpdateServerProperties(m_CurrentEditorModel, m_IsNewServer);
  }
  m_CurrentEditorModel = nullptr;
  m_EditorDialog->close();
  delete m_EditorDialog;
  m_EditorDialog = nullptr;
}

void
DeepLearningServerPanel::ShowEditorDialog()
{
  // Create a new dialog
  m_EditorDialog = new QDialog(this->window());
  m_EditorDialog->setWindowTitle(tr("Deep Learning Extension Server Configuration"));
  m_Editor = new DeepLearningServerEditor(m_EditorDialog);
  connect(m_EditorDialog,
          &QDialog::finished,
          this,
          &DeepLearningServerPanel::onServerEditorFinished);

  m_Editor->SetModel(m_CurrentEditorModel);

  QVBoxLayout *lo = new QVBoxLayout(m_EditorDialog);
  QDialogButtonBox *bbox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, m_EditorDialog);
  connect(bbox, &QDialogButtonBox::accepted, m_EditorDialog, &QDialog::accept);
  connect(bbox, &QDialogButtonBox::rejected, m_EditorDialog, &QDialog::reject);

  m_EditorDialog->setLayout(lo);
  lo->addWidget(m_Editor);
  lo->addWidget(bbox);
  m_EditorDialog->setModal(true);
  m_EditorDialog->open();
}

void
DeepLearningServerPanel::on_btnNew_clicked()
{
  // Create a new server for editing
  m_CurrentEditorModel = DeepLearningServerPropertiesModel::New();
  m_IsNewServer = true;
  ShowEditorDialog();
}

void
DeepLearningServerPanel::on_btnEdit_clicked()
{
  // Create a new server for editing
  m_CurrentEditorModel = m_Model->GetServerProperties();
  if(m_CurrentEditorModel)
  {
    m_IsNewServer = false;
    ShowEditorDialog();
  }
}

void
DeepLearningServerPanel::on_btnDelete_clicked()
{
  m_Model->DeleteCurrentServer();
}


void
DeepLearningServerPanel::on_btnReconnect_clicked()
{
  this->resetConnection();
}
