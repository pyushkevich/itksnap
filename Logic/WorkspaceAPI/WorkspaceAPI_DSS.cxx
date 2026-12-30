// The part of WorkspaceAPI that talks to the distributed segmentation server
// (DSS): tickets are created, uploaded and downloaded here. It is only built
// when SNAP_WITH_DSS is on.
#include "WorkspaceAPI.h"
#include "IRISException.h"
#include "AllPurposeProgressAccumulator.h"
#include "FormattedTable.h"
#include "RESTClient.h"
#include "itkCommand.h"
#include "itksys/Directory.hxx"
#include "itksys/SystemTools.hxx"
#include "json/json.h"

using namespace std;
using itksys::SystemTools;
using itksys::Directory;

void WorkspaceAPI::UploadWorkspace(const char *url, int ticket_id,
                                   const char *wsfile_suffix,
                                   CommandType *cmd_progress) const
{
  // There is a lot of progress to keep track of so we create an accumulator
  SmartPtr<AllPurposeProgressAccumulator> accum = AllPurposeProgressAccumulator::New();
  if(cmd_progress)
    accum->AddObserver(itk::ProgressEvent(), cmd_progress);

  // Create a command that can be passed on to the export code
  SmartPtr<CommandType> cmd_export = accum->RegisterITKSourceViaCommand(0.5);

  // Create a second accumulator for the upload. This is because we do not yet know how
  // many files we will be uploading (not until the export is done)
  SmartPtr<AllPurposeProgressAccumulator> accum_upload = AllPurposeProgressAccumulator::New();
  accum->RegisterSource(accum_upload, 0.5);

  // Create temporary directory for the export
  string tempdir = GetTempDirName();
  SystemTools::MakeDirectory(tempdir);

  // Export the workspace file to the temporary directory
  char ws_fname_buffer[4096];
  snprintf(ws_fname_buffer, 4096, "%s/ticket_%08d%s.itksnap", tempdir.c_str(), ticket_id, wsfile_suffix);
  ExportWorkspace(ws_fname_buffer, cmd_export);

  // Count the number of files in the directory
  std::vector<std::string> fn_to_upload;
  Directory dir;
  dir.Load(tempdir);
  for(int i = 0; i < dir.GetNumberOfFiles(); i++)
    {
    const char *thisfile = dir.GetFile(i);
    string file_full_path = SystemTools::CollapseFullPath(thisfile, dir.GetPath());
    if(!SystemTools::FileIsDirectory(file_full_path))
      fn_to_upload.push_back(file_full_path);
    }

  cout << "Exported workspace to " << ws_fname_buffer << endl;

  // Create a source for transfer progress
  void *transfer_progress_src = accum_upload->RegisterGenericSource(fn_to_upload.size(), 1.0);

  // For each of the files in the directory upload it
  for(int i = 0; i < fn_to_upload.size(); i++)
    {
    const char *fn = fn_to_upload[i].c_str();

    DSSRESTClient rcu;

    // Set progress callback
    rcu.SetProgressCallback(transfer_progress_src,
                            AllPurposeProgressAccumulator::GenericProgressCallback);

    // TODO: this is disgraceful!
    std::map<string, string> empty_map;
    if(!rcu.UploadFile(url, fn, empty_map, ticket_id))
      throw IRISException("Failed up upload file %s (%s)", fn, rcu.GetResponseText());

    // Reset progress counter for next run
    accum_upload->StartNextRun(transfer_progress_src);

    cout << "Upload " << fn << " (" << rcu.GetUploadStatistics() << ")" << endl;
    }

  // Finish with the progress
  accum_upload->UnregisterAllSources();
  accum->UnregisterAllSources();

  // TODO: we should verify that all the files were successfully sent, via MD5
}

int WorkspaceAPI::CreateWorkspaceTicket(const string &service_desc,
                                        CommandType *cmd_progress,
                                        const TicketParameterMap &params) const
{
  // What is specified - name or githash?
  std::string which_desc;
  if(service_desc.length() == 40 &&
     service_desc.find_first_not_of("0123456789abcdef") == string::npos)
    {
    which_desc = "githash";
    }
  else
    {
    which_desc = "name";
    }

  // Create a new ticket
  DSSRESTClient rc;
  if(!rc.Post("api/tickets","%s=%s", which_desc.c_str(), service_desc.c_str()))
    throw IRISException("Failed to create new ticket (%s)", rc.GetResponseText());

  int ticket_id = atoi(rc.GetOutput());

  cout << "Created new ticket (" << ticket_id << ")" << endl;

  // Set the job parameters. We do this before uploading, so that a parameter
  // that the server rejects is reported before the time is spent on the upload
  if(params.size())
    {
    Json::Value root(Json::objectValue);
    for(auto &kv : params)
      root[kv.first] = kv.second;
    std::string body = Json::FastWriter().write(root);

    DSSRESTClient rcp;
    rcp.SetRequestHeader("Content-Type", "application/json");
    if(!rcp.Post("api/tickets/%d/params", "%s", ticket_id, body.c_str()))
      {
      // Don't leave an empty ticket behind
      long http_code = rcp.GetHTTPCode();
      std::string response = rcp.GetResponseText();
      rc.Get("api/tickets/%d/delete", ticket_id);

      if(http_code == 404)
        throw IRISException("Failed to set parameters for ticket %d: this DSS server does not "
                            "support job parameters (requires itksnap-dss-server 0.4.0 or later)",
                            ticket_id);
      throw IRISException("Failed to set parameters for ticket %d (%s)",
                          ticket_id, response.c_str());
      }
    }

  // Locally export and upload the workspace
  UploadWorkspace("api/tickets/%d/files/input", ticket_id, "", cmd_progress);

  // Mark this ticket as ready
  if(!rc.Post("api/tickets/%d/status","status=ready", ticket_id))
    throw IRISException("Failed to mark ticket as ready (%s)", rc.GetResponseText());

  cout << "Changed ticket status to (" << rc.GetOutput() << ")" << endl;

  return ticket_id;
}

string WorkspaceAPI::DownloadTicketFiles(
    int ticket_id, const char *outdir, bool provider_mode,
    const char *area, const char *workspace_filename,
    CommandType *cmd_progress)
{
  // Output string
  ostringstream oss;

  // Provider mode-specific settings
  const char *url_base = (provider_mode) ? "api/pro" : "api";

  // Progress stuff
  SmartPtr<AllPurposeProgressAccumulator> accum = AllPurposeProgressAccumulator::New();
  if(cmd_progress)
    accum->AddObserver(itk::ProgressEvent(), cmd_progress);

  // First off, get the list of all files for this ticket
  DSSRESTClient rc;
  if(!rc.Get("%s/tickets/%d/files/%s", url_base, ticket_id, area))
    throw IRISException("Failed to get list of files for ticket %d (%s)",
      ticket_id, rc.GetResponseText());

  // The output is in the form of a CSV, easiest to just parse it
  FormattedTable ft;
  ft.ParseCSV(rc.GetOutput());

  // Are there any files?
  if(ft.Rows() == 0 || ft.Columns() < 2)
    throw IRISException("Empty or invalid list of files for ticket %d", ticket_id);

  // Create the output directory
  if(!SystemTools::MakeDirectory(outdir))
    throw IRISException("Unable to create output directory %s", outdir);

  // Progress source
  void *transfer_progress_src = accum->RegisterGenericSource(ft.Rows(), 1.0);
  rc.SetProgressCallback(transfer_progress_src,
                         AllPurposeProgressAccumulator::GenericProgressCallback);

  // Iterate over the dictionary
  for(int iFile = 0; iFile < ft.Rows(); iFile++)
    {
    // Where we will write this file to
    int file_index = atoi(ft(iFile,0).c_str());
    string file_name = ft(iFile, 1);

    // If the filename is an '.itksnap' file, and the user requested a different filename
    // for the workspace, make the substitution
    if(workspace_filename
       && itksys::SystemTools::GetFilenameLastExtension(file_name) == ".itksnap")
      {
      file_name = workspace_filename;
      }

    // Make it into a full path
    string file_path = SystemTools::CollapseFullPath(file_name.c_str(), outdir);

    // Create a file handle
    FILE *fout = fopen(file_path.c_str(), "wb");
    rc.SetOutputFile(fout);

    if(!rc.Get("%s/tickets/%d/files/%s/%d", url_base, ticket_id, area, file_index))
      throw IRISException("Failed to download file %s for ticket %d (%s)",
        file_name.c_str(), ticket_id, rc.GetResponseText());

    rc.SetOutputFile(NULL);
    fclose(fout);

    // Start next run of uploading
    accum->StartNextRun(transfer_progress_src);

    oss << file_path << endl;
    }

  accum->UnregisterAllSources();

  return oss.str();
}
