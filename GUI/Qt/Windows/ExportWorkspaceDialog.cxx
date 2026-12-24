#include "ExportWorkspaceDialog.h"
#include "ui_ExportWorkspaceDialog.h"
#include "FileChooserPanelWithHistory.h"

#include "SNAPQtCommon.h"
#include <QFileInfo>
#include <QPushButton>

ExportWorkspaceDialog::ExportWorkspaceDialog(QWidget *parent) :
  QDialog(parent),
  ui(new Ui::ExportWorkspaceDialog)
{
  // Use parent's double buffering attributes
  if(parent)
    this->setAttribute(Qt::WA_PaintOnScreen, parent->testAttribute(Qt::WA_PaintOnScreen));

  // Set an object name for scripting
  this->setObjectName("dlgExportWorkspace");

  ui->setupUi(this);

  // Connect up
  connect(this, SIGNAL(accepted()), ui->filePanel, SLOT(onFilenameAccept()));

  // The subfolder checkbox tells the name of the subfolder
  m_SubfolderText = ui->chkSubfolder->text();
  connect(ui->filePanel, SIGNAL(absoluteFilenameChanged(QString)),
          this, SLOT(onFilenameChanged(QString)));
}

QString ExportWorkspaceDialog::subfolderName(const QString &workspace_file)
{
  // There is only a subfolder for a workspace file on this computer, with a
  // name and the .itksnap extension
  QFileInfo fi(workspace_file);
  if(workspace_file.contains("://") || fi.isDir() || fi.completeBaseName().isEmpty()
     || fi.suffix().compare("itksnap", Qt::CaseInsensitive) != 0)
    return QString();

  return fi.completeBaseName() + "_data";
}

void ExportWorkspaceDialog::onFilenameChanged(QString filename)
{
  QString subfolder = subfolderName(filename);
  ui->chkSubfolder->setText(subfolder.isEmpty()
                            ? m_SubfolderText
                            : QString("%1 (%2)").arg(m_SubfolderText, subfolder));

  // The file panel also takes URLs, but the export is to this computer. The
  // panel has just set its own error text for this filename, so ours replaces it
  if(filename.contains("://"))
    ui->filePanel->setErrorText(tr("A workspace can only be exported to a folder on this computer."));

  // Without the name of a workspace file there is nothing to export to
  ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(!subfolder.isEmpty());
}

ExportWorkspaceDialog::~ExportWorkspaceDialog()
{
  delete ui;
}

ExportWorkspaceDialog::QueryResult
ExportWorkspaceDialog::showDialog(QWidget *parent, GlobalUIModel *model)
{
  QueryResult result;

  // Configure the dialog
  ExportWorkspaceDialog dialog(parent);
  dialog.ui->filePanel->
      initializeForSaveFile(model, tr("Workspace File"), "Project",
                            tr("ITK-SNAP Workspace Files (*.itksnap)"),
                            true, QString());
  dialog.onFilenameChanged(dialog.ui->filePanel->absoluteFilename());

  // Launch the dialog
  if(dialog.exec() == QDialog::Accepted)
    {
    result.filename = dialog.ui->filePanel->absoluteFilename();
    result.subfolder = dialog.ui->chkSubfolder->isChecked();
    result.subfolderName = subfolderName(result.filename);
    result.anonymous = dialog.ui->chkAnonymous->isChecked();
    result.open = dialog.ui->chkOpen->isChecked();
    }

  return result;
}
