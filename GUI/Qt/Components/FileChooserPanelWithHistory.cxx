#include "FileChooserPanelWithHistory.h"
#include "ui_FileChooserPanelWithHistory.h"

#include <QMenu>
#include <GlobalUIModel.h>
#include <HistoryManager.h>
#include "FileExistenceCache.h"
#include <IRISApplication.h>
#include <QFileInfo>
#include <QKeyEvent>
#include <QDir>
#include <QFileDialog>
#include <QRegularExpression>
#include <SNAPQtCommon.h>
#include <ImageIORemote.h>
#include <QtLineEditCoupling.h>
#include <QtWidgetActivator.h>
#include <PropertyValueCondition.h>


FileChooserPanelWithHistory::FileChooserPanelWithHistory(QWidget *parent) :
  QWidget(parent),
  ui(new Ui::FileChooserPanelWithHistory)
{
  ui->setupUi(this);

  // INitialize vars
  m_Model = NULL;
  m_oracleTarget = NULL;

  // History menu
  QMenu *history = new QMenu(tr("History"), ui->btnHistory);
  ui->btnHistory->setMenu(history);

  // Mark history entries whose files are found missing, even while the menu
  // is open
  connect(FileExistenceCache::instance(), &FileExistenceCache::statusChanged,
          history, [history]() { UpdateRecentFileActions(history); });

  // Set up an event filter
  ui->inFilename->installEventFilter(this);

  // Remote folders cannot be browsed, so the browse button is disabled while
  // the filename is a URL
  m_FilenameModel = NewSimpleConcreteProperty(std::string());
  makeCoupling(ui->inFilename, m_FilenameModel.GetPointer());
  new QtWidgetActivator(
        ui->btnBrowse, QList<QObject *>({ui->btnBrowse}),
        PropertyValueCondition<ConcreteSimpleStringProperty>::New(
          m_FilenameModel, [](const std::string &text) { return !IsRemoteImageURL(text); }));

  // Connect up the format selector to the filename
  connect(ui->inFormat, SIGNAL(textActivated(QString)), this, SLOT(setActiveFormat(QString)));

  // This flag should be false almost always
  m_keepActiveFormatOnFilenameUpdate = false;

  // Allow directory creation? No by default for compatibility
  m_allowCreateDir = false;

  // Load/Save multiple files. Default off
  m_MultiFilesMode = false;
}

FileChooserPanelWithHistory::~FileChooserPanelWithHistory()
{
  delete ui;
}

void FileChooserPanelWithHistory::populateHistory()
{
  if(m_historyCategory.size() > 0)
    {
    // Get the history string lists
    HistoryManager *hm =
        m_Model->GetDriver()->GetSystemInterface()->GetHistoryManager();

    QStringList local_history =
        toQStringList(hm->GetLocalHistory(m_historyCategory.toStdString()));
    QStringList global_history =
        toQStringList(hm->GetGlobalHistory(m_historyCategory.toStdString()));

    // Fill out the menu
    QMenu *menu = ui->btnHistory->menu();
    PopulateHistoryMenu(menu, this, SLOT(onHistorySelection()),
                        local_history, global_history);
    ui->btnHistory->setEnabled(menu->actions().size() > 0);
    ui->btnHistory->setVisible(true);
    }
  else
    {
    ui->btnHistory->setVisible(false);
    }
}

void FileChooserPanelWithHistory::parseFilters(const QString &activeFormat)
{
  // Clear the filters
  m_Filter.clear();
  ui->inFormat->clear();

  m_defaultFormat = activeFormat;

  // Split the pattern into pieces
  QStringList pats = m_filePattern.split(";;");

  // Split each piece
  foreach(QString pat, pats)
    {
    // Handle patterns in parentheses
    QRegularExpression rx("(.*)\\((.*)\\)");
    auto match = rx.match(pat);
    if(match.hasMatch())
      {
      // Split into title and list of extensions
      QString title = match.captured(1).trimmed();
      QString extliststr = match.captured(2).trimmed();

      // Store the extension
      QStringList extlist = extliststr.split(" ");
      QStringList extlistclean;

      foreach (QString myext, extlist)
        {
        int pos = myext.indexOf(".");
        if(pos >= 0)
          extlistclean.push_back(myext.mid(pos+1));
        }

      // Make sure every title has somethign!
      if(extlistclean.size() == 0)
        extlistclean.push_back(QString());

      // Append this info
      m_Filter[title] = extlistclean;

      // Add the title to the format dropbox
      ui->inFormat->addItem(title);

      // Use this filter
      if(m_defaultFormat.length() == 0)
        m_defaultFormat = title;
      }
    }

  // Update the combo box
  this->setCurrentFormatText(m_defaultFormat);

  // Show or hide the format panel depending on the number of formats available
  ui->panelFormat->setVisible(m_Filter.size() > 1);
}


QString FileChooserPanelWithHistory::fixExtension() const
{
  // This method appends the extension to the currently entered filename if the
  // currently entered filename does not have an extension already. This is so
  // that we can type in test and it gets saved as test.png
  QString filename = (m_MultiFilesMode && m_SelectedFiles.length() > 1) ?
        m_SelectedFiles.first() : ui->inFilename->text();
  QString filenameAbs = this->absoluteFilenameKeepExtension(filename);

  // A URL with a query or fragment does not end in the filename
  bool url = isURL(filename);
  bool url_with_query = url && (filename.contains('?') || filename.contains('#'));

  // Cases when we don't append the extension
  if(filename.length() == 0 ||                  // No filename entered
     url_with_query ||                          // URL does not end in the filename
     m_defaultFormat.length() == 0 ||           // No current format selected
     m_Filter[m_defaultFormat].size() == 0 ||   // Current format does not have any extensions
     (!url && QFileInfo(filenameAbs).isDir()) ||// Selected filename is a directory
     m_forceExtension == false)                 // User asked not to do this
    return filename;

  // Check if the filename already has one of the extensions for the selected format
  foreach(QString ext, m_Filter[m_defaultFormat])
    {
    if(ext.length())
      {
      QString eext = QString(".%1").arg(ext);
      if(filename.endsWith(eext))
        return filename;
      }
    }

  // Default extension is the first extension in the accepted list
  QString defaultExt = m_Filter[m_defaultFormat].front();

  // Is the thing the user typed in ending with a dot? Avoid having two dots
  if(filename.endsWith("."))
    return filename + defaultExt;

  // Otherwise, return the filename with the default extension
  return filename + "." + defaultExt;
}

void FileChooserPanelWithHistory::initializeForOpenFile(
    GlobalUIModel *model,
    const QString &labelText,
    const QString &historyCategory,
    const QString &filePattern,
    const QString &initialFile,
    const QString &activeFormat)
{
  // State
  m_Model = model;
  m_openMode = true;
  m_MultiFilesMode = false;
  m_filePattern = filePattern;
  m_historyCategory = historyCategory;
  m_forceExtension = false;

  // Compute the suffix
  parseFilters(activeFormat);

  // Initial UI values
  ui->label->setText(labelText);

  // Populate the history
  this->populateHistory();

  // Clear the error fields
  ui->outError->clear();
  ui->outSavePath->clear();

  // Get the working directory based on history or main image
  m_workingDir = GetFileDialogPath(m_Model, m_historyCategory.toStdString().c_str());

  // Set the initial file
  if(initialFile.length())
    {
    // If activeFormat was specified, we want to prevent the command from guessing
    // the format from the filename, we want it to trust the activeFormat provided
    // by the user instead
    if(activeFormat.length())
      m_keepActiveFormatOnFilenameUpdate = true;

    this->updateFilename(initialFile);

    m_keepActiveFormatOnFilenameUpdate = false;
    }
  else
    {
    // Update the display
    on_inFilename_textChanged(ui->inFilename->text());
    }
}

void FileChooserPanelWithHistory::initializeForOpenFiles(
    GlobalUIModel *model,
    const QString &labelText,
    const QString &historyCategory,
    const QString &filePattern,
    const QString &initialFile,
    const QString &activeFormat)
{
  initializeForOpenFile(model, labelText, historyCategory,
                        filePattern, initialFile, activeFormat);

  // overwrite member to set to directory mode
  m_MultiFilesMode = true;
}

void FileChooserPanelWithHistory::initializeForSaveFile(
    GlobalUIModel *model,
    const QString &labelText,
    const QString &historyCategory,
    const QString &filePattern,
    bool force_extension,
    const QString &initialFile,
    const QString &activeFormat)
{
  // State
  m_Model = model;
  m_openMode = false;
  m_MultiFilesMode = false;
  m_filePattern = filePattern;
  m_historyCategory = historyCategory;
  m_forceExtension = force_extension;

  // Compute the suffix
  parseFilters(activeFormat);

  // Initial UI values
  ui->label->setText(labelText);

  // Populate the history
  this->populateHistory();

  // Clear the error fields
  ui->outError->clear();
  ui->outSavePath->clear();

  // Get the working directory based on history or main image
  m_workingDir = GetFileDialogPath(m_Model, m_historyCategory.toStdString().c_str());

  // Set the initial file
  if(initialFile.length())
    {
    // Update the filename and working directory based on the initial file
    this->updateFilename(initialFile);    
    }
  else
    {
    // Initialize the dialog with a default filename
    QString default_basename = "Untitled";
    ui->inFilename->setText(QString("%1.%2").arg(default_basename, m_Filter[m_defaultFormat].front()));
    }

  // Highlight just the filename
  highlightFilename();

  // Update the display
  on_inFilename_textChanged(ui->inFilename->text());
}

void FileChooserPanelWithHistory::highlightFilename()
{
  // Select the part of the filename minus the extension. For a URL, select
  // just the name of the file, not the server and folder.
  QString text = ui->inFilename->text();
  int start = isURL(text) ? text.lastIndexOf('/') + 1 : 0;
  foreach(QString ext, m_Filter[m_defaultFormat])
    {
    if(text.endsWith(ext, Qt::CaseInsensitive) && text.length() - (1+ext.length()) > start)
      {
      ui->inFilename->setSelection(start, text.length() - (1+ext.length()) - start);
      return;
      }
    }
}

void FileChooserPanelWithHistory::addButton(QWidget *button)
{
  ui->wButtonPanel->layout()->addWidget(button);
}

void FileChooserPanelWithHistory::setCustomFormatOracle(QObject *target, const char *slot)
{
  m_oracleTarget = target;
  m_oracleSlot = slot;
}

void FileChooserPanelWithHistory::onHistorySelection()
{
  // Get the absolute filename
  QAction *action = static_cast<QAction *>(this->sender());
  this->updateFilename(action->data().toString());
}

void FileChooserPanelWithHistory::updateFilename(QString filename)
{
  // A URL is shown as it is, and does not change the working directory
  if(isURL(filename))
    {
    if(filename == ui->inFilename->text())
      on_inFilename_textChanged(filename);
    else
      ui->inFilename->setText(filename);
    return;
    }

  QFileInfo fi(filename);
  QString new_file;

  // If the filename given is relative, define it relative to the working directory
  if(fi.isRelative())
    fi = QFileInfo(m_workingDir, filename);

  // If the path exists, use it as the new working directory
  if(fi.absoluteDir().exists() || (!m_openMode && m_allowCreateDir))
    {
    m_workingDir = fi.absolutePath();
    new_file = fi.fileName();
    }
  else
    {
    new_file = fi.absoluteFilePath();
    }

  // Make sure the update code executes even if the text is not changed
  if(new_file == ui->inFilename->text())
    on_inFilename_textChanged(new_file);
  else if (m_MultiFilesMode && m_SelectedFiles.length() > 1)
    {
    std::ostringstream oss;
    oss << new_file.toStdString() << " and " << m_SelectedFiles.length() - 1 << " files";
    QString multi_files(oss.str().c_str());
    ui->inFilename->setText(multi_files);
    }
  else
    ui->inFilename->setText(new_file);

}

QString FileChooserPanelWithHistory::absoluteFilename() const
{
  QString fix_ext = this->fixExtension();
  if(isURL(fix_ext))
    return fix_ext;

  QFileInfo fi(fix_ext);
  if(fi.isAbsolute())
    return fi.absoluteFilePath();

  QFileInfo fi2(QDir(m_workingDir), fix_ext);
  return fi2.absoluteFilePath();
}

void FileChooserPanelWithHistory::setFilename(QString filename)
{
  this->updateFilename(filename);
}

QString FileChooserPanelWithHistory::absoluteFilenameKeepExtension(const QString &text) const
{
  if(isURL(text))
    return text;

  QFileInfo fi(text);
  if(fi.isAbsolute())
    return fi.absoluteFilePath();

  QFileInfo fi2(QDir(m_workingDir), text);
  return fi2.absoluteFilePath();
}

QString FileChooserPanelWithHistory::activeFormat() const
{
  return m_defaultFormat;
}

QString FileChooserPanelWithHistory::errorText() const
{
  return ui->outError->text();
}

void FileChooserPanelWithHistory::setErrorText(const QString &text)
{
  ui->outError->setText(text);
}

void FileChooserPanelWithHistory::setAllowCreateDir(bool value)
{
  m_allowCreateDir = value;
}

void FileChooserPanelWithHistory::onFilenameAccept()
{
  // The folder of a URL is not a local folder to remember
  if(isURL(this->absoluteFilename()))
    return;

  QDir myDir = QFileInfo(this->absoluteFilename()).absoluteDir();
  if(myDir.exists())
    UpdateFileDialogPathForCategory(m_historyCategory.toStdString().c_str(),
                                    myDir.absolutePath());
}

void FileChooserPanelWithHistory::setActiveFormat(QString format)
{
  if(format == m_defaultFormat)
    return;

  // Change the format
  QString oldFormat = m_defaultFormat;
  m_defaultFormat = format;

  // In open mode, we don't tweak the extension
  if(m_openMode)
    {
    // If there was previously an error about an unspecified format,
    // clear it because the user manually overrode by selecting a
    // new format
    // TODO: this is hacky!
    if(ui->outError->text() == QString("Unable to recognize file format"))
      {
      ui->outError->clear();
      }

    emit activeFormatChanged(activeFormat());
    return;
    }

  // Get the default new suffix
  QString newSuffix = m_Filter[format].front();

  // If the one of the recognized extensions is currently selected, replace it
  QString fn = ui->inFilename->text();
  foreach (QString ext, m_Filter[oldFormat])
    {
    QString eext = QString(".%1").arg(ext);
    if(fn.endsWith(eext, Qt::CaseInsensitive))
      {
      fn = fn.mid(0, fn.length() - ext.length()) + newSuffix;
      break;
      }
    }

  // Modify the extension if it was not overridden
  if(fn != ui->inFilename->text())
    {
    ui->inFilename->setText(fn);
    }

  // Highlight the filename
  highlightFilename();
  emit activeFormatChanged(activeFormat());
}

void FileChooserPanelWithHistory::on_btnBrowse_clicked()
{
  // Get the file name
  QStringList selected;

  // Where to open the dialog?
  QFileInfo bfi(QDir(m_workingDir), ui->inFilename->text());
  if(!bfi.absoluteDir().exists())
    bfi = QFileInfo(m_workingDir);

  QString browseDir = bfi.absoluteFilePath();

  // Create a file dialog
  QFileDialog dialog(this, ui->label->text());

  if(m_openMode)
    {
    if (m_MultiFilesMode)
      dialog.setFileMode(QFileDialog::ExistingFiles);
    else
      dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setAcceptMode(QFileDialog::AcceptOpen);
    }
  else
    {
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    }

  if(browseDir.length())
    {
    QFileInfo file_info(browseDir);
    if(file_info.isDir())
      {
      dialog.setDirectory(file_info.absoluteFilePath() + "/");
      }
    else
      {
      dialog.setDirectory(file_info.absolutePath() + "/");
      dialog.selectFile(file_info.fileName());
      }
    }

  // Create a single filter that combines all of the extensions for all image types
  // If any of the extensions is missing, there will be no filter at all
  QStringList flatExtensionList;
  QStringList formatList;
  QString formatEntry;
  QString defaultExtension;
  bool have_empty = false;
  foreach(QString format, m_Filter.keys())
    {
    QStringList formatExtensionList;
    foreach(QString ext, m_Filter[format])
      {
#ifdef __APPLE__
      // On MacOS, compound extensions are a problem
      int pos = ext.lastIndexOf(".");
      if(pos >= 0)
        {
        if(m_openMode)
          ext = ext.replace('.','*');
        }
#endif
      if(ext.length())
        {
        QString eext = QString("*.%1").arg(ext);
        flatExtensionList << eext;
        formatExtensionList << eext;
        }
      else
        {
        have_empty = true;
        formatExtensionList << "*";
        }
      }

    QString line = QString("%1 (%2)").arg(format).arg(formatExtensionList.join(" "));
    formatList << line;

    if(m_defaultFormat == format)
      {
      formatEntry = line;
      defaultExtension = m_Filter[format].first();
      }
    }

  if(m_openMode)
    {
    QString allext = flatExtensionList.join(" ");
    if(!have_empty && allext.length())
      {
      dialog.setNameFilter(allext);
      }
    }
  else
    {
#ifdef __APPLE__
    // On MacOS, compound extensions are a problem, see Qt bug QTBUG-44227
    dialog.setDefaultSuffix(defaultExtension);

#else
    dialog.setNameFilters(formatList);
    dialog.selectNameFilter(formatEntry);
#endif
    }

  if(dialog.exec() && dialog.selectedFiles().size())
    selected = dialog.selectedFiles();

  if(selected.length())
    {
    m_SelectedFiles.clear();
    for (auto n : selected)
      m_SelectedFiles.push_back(n);

    // Update single file selection
    this->updateFilename(selected.first());
    }
}

QString FileChooserPanelWithHistory::guessFormat(const QString &text)
{
  QString newFormat;

  // Try using the oracle
  if(m_oracleTarget)
    {
    QMetaObject::invokeMethod(m_oracleTarget, m_oracleSlot, Qt::DirectConnection,
                              Q_RETURN_ARG(QString, newFormat),
                              Q_ARG(QString, text));
    }

  // If the oracle failed, try to guess
  if(newFormat.isNull())
    {
    foreach(QString format, m_Filter.keys())
      {
      foreach(QString ext, m_Filter[format])
        {
        QString eext = QString(".%1").arg(ext);
        if(ext.length() && text.endsWith(eext))
          {
          newFormat = format;
          break;
          }
        }
      }
    }

  return newFormat;
}

void FileChooserPanelWithHistory::setCurrentFormatText(const QString &format)
{
#if QT_VERSION >= 0x050000
  ui->inFormat->setCurrentText(format);
#else
  for(int i = 0; i < ui->inFormat->count(); i++)
    if(ui->inFormat->itemText(i) == format)
      {
      ui->inFormat->setCurrentIndex(i);
      break;
      }
#endif
}

bool FileChooserPanelWithHistory::isURL(const QString &text)
{
  return IsRemoteImageURL(to_utf8(text));
}

bool FileChooserPanelWithHistory::isFilenameNonAscii(const QString &text)
{
#ifdef WIN32
  QString prev_loc = std::setlocale(LC_ALL, nullptr);
  if (prev_loc.endsWith(".utf8") || prev_loc.endsWith(".UTF8"))
    return false;
  for(int i = 0; i < text.length(); i++)
    {
    if(text[i].unicode() > 127)
      return true;
    }
#endif

  return false;
}

void FileChooserPanelWithHistory::on_inFilename_textChanged(const QString &text)
{
  // The filename has changed. The first thing we do is to see if the filename has
  // an extension that matches one of our supported extensions. If it does, then
  // we change the active format to be that format
  QString format;
  QString intext = m_MultiFilesMode ? m_SelectedFiles.first() : text;

  // Do we want to trust the currently set format (i.e., provided by caller when
  // calling initialize)
  if(m_keepActiveFormatOnFilenameUpdate)
    format = m_defaultFormat;
  else
    format = guessFormat(absoluteFilenameKeepExtension(intext));

  if(format.length())
    {
    m_defaultFormat = format;
    this->setCurrentFormatText(format);
    emit activeFormatChanged(format);
    }

  else if(m_openMode)
    {
    m_defaultFormat = QString();
    ui->inFormat->setCurrentIndex(-1);
    emit activeFormatChanged(format);
    }

  // At this point the format might have been changed to match the filename
  // Get the fileinfo for this file
  QString file_ext = this->fixExtension();
  QFileInfo fi(file_ext), fiwd;
  if(fi.isRelative())
    fiwd = QFileInfo(m_workingDir, file_ext);
  else
    fiwd = fi;

  // Clear the output messages
  ui->outSavePath->clear();
  ui->outError->clear();

  // A URL cannot be checked like a local file. Only some kinds of URLs can be
  // saved to.
  if(isURL(file_ext))
    {
    if(m_openMode)
      {
      if(ui->inFormat->currentIndex() == -1)
        ui->outError->setText(tr("Unable to recognize file format"));
      }
    else if(!CanSaveToURL(to_utf8(file_ext)))
      {
      ui->outError->setText(tr("Files cannot be saved to this kind of URL. "
                               "Use an scp://, sftp:// or fw:// URL, or a local file."));
      }
    emit absoluteFilenameChanged(absoluteFilename());
    return;
    }

  // Changes to the text box will be used to populate the error text
  if(m_openMode)
    {
    // Does the file exist?
    if(intext.length() && !fiwd.exists())
      ui->outError->setText(tr("The file does not exist"));
    else if(intext.length() && !fiwd.isReadable())
      ui->outError->setText(tr("The file is not readable"));
    else if(ui->inFormat->currentIndex() == -1 && ui->inFilename->text().length())
      ui->outError->setText(tr("Unable to recognize file format"));
    else if(isFilenameNonAscii(fiwd.absoluteFilePath()))
      ui->outError->setText(tr("The filename contains unsupported characters"));
    else
      ui->outError->setText("");

    // For relative paths, inform the user where the file will be saved in
    if(fi.isRelative() && !fi.isDir())
      {
      QString saveDir = fiwd.isDir() ? fiwd.absoluteFilePath() : fiwd.absolutePath();
      ui->outSavePath->setText(tr("Path: %1").arg(saveDir));
      }
    }
  else
    {
    if(text.length())
      {
      // Get the extension
      QString saveFile = this->fixExtension();
      QFileInfo fi(saveFile);

      // If the file is a directory, we don't give any errors, as the user is probably just typing.
      // The listeners are still told, since the filename has changed
      if(fi.isDir())
        {
        emit absoluteFilenameChanged(absoluteFilename());
        return;
        }

      // For relative paths, inform the user where the file will be saved in
      if(fi.isRelative())
        {
        QString saveDir = fiwd.isDir() ? fiwd.absoluteFilePath() : fiwd.absolutePath();
        ui->outSavePath->setText(tr("Path: %1").arg(saveDir));
        }

      // Does the file exist?
	  if (isFilenameNonAscii(fiwd.absoluteFilePath()))
		ui->outError->setText(tr("The filename contains unsupported characters"));
      else if(fiwd.exists())
        ui->outError->setText(tr("Existing file will be overwritten!"));
      }
    }

  emit absoluteFilenameChanged(absoluteFilename());
}

bool FileChooserPanelWithHistory::eventFilter(QObject *obj, QEvent *ev)
{
  /*
  if(obj == ui->inFilename)
    {
    if(ev->type() == QEvent::KeyPress)
      {
      QKeyEvent *keyEvent = static_cast<QKeyEvent *>(ev);
      if(keyEvent->key() == Qt::Key_Tab)
        {
        if(ui->inFilename->completer()->completionCount())
          {
          ui->inFilename->completer()->complete();
          return true;
          }
        }
      }
    } */

  return QObject::eventFilter(obj, ev);

}

