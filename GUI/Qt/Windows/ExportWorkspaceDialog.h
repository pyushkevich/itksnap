#ifndef EXPORTWORKSPACEDIALOG_H
#define EXPORTWORKSPACEDIALOG_H

#include <QDialog>

namespace Ui {
class ExportWorkspaceDialog;
}

class GlobalUIModel;

/**
 * Dialog that asks where to export the workspace to and how its images and
 * meshes should be stored there.
 */
class ExportWorkspaceDialog : public QDialog
{
  Q_OBJECT

public:

  struct QueryResult
  {
    // The workspace file to export to, null if the user cancelled
    QString filename;

    // Put the images and meshes in a subfolder, not next to the workspace file
    bool subfolder = false;

    // The name of that subfolder, which comes from the name of the workspace file
    QString subfolderName;

    // Give the files names that have nothing from their current names and
    // save all images as NIFTI
    bool anonymous = false;

    // Open the exported workspace in place of the current one when done
    bool open = false;
  };

  static QueryResult showDialog(QWidget *parent, GlobalUIModel *model);

  /**
   * The subfolder for the images and meshes of a workspace file, empty if
   * the name is not that of an .itksnap file on this computer
   */
  static QString subfolderName(const QString &workspace_file);

private slots:

  // Shows the name of the subfolder in the checkbox as the filename changes,
  // and only allows Ok for a workspace file on this computer
  void onFilenameChanged(QString filename);

protected:

  // Constructor is protected, use static methods to launch
  explicit ExportWorkspaceDialog(QWidget *parent = 0);
  ~ExportWorkspaceDialog();

private:
  Ui::ExportWorkspaceDialog *ui;

  // The text of the subfolder checkbox as it is in the form
  QString m_SubfolderText;

};

#endif // EXPORTWORKSPACEDIALOG_H
