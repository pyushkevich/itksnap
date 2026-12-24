#include "WorkspaceAPI.h"
#include "IRISException.h"
#include "itksys/MD5.h"
#include "itksys/Directory.hxx"
#include "itksys/SystemTools.hxx"
#include "itksys/RegularExpression.hxx"
#include "FormattedTable.h"
#include "GuidedNativeImageIO.h"
#include "ColorLabelTable.h"
#include "MultiChannelDisplayMode.h"
#include "RESTClient.h"
#include "itkCommand.h"
#include "GuidedMeshIO.h"
#include "MeshIODelegates.h"
#include <vtkPolyData.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkCellData.h>
#include <vtkSmartPointer.h>
#include <vtkNew.h>
#include <memory>
#include "ImageIORemote.h"
#include "IRISApplication.h"
#include "json/json.h"

// The path of a layer as stored in the workspace. Remote URLs are kept as
// they are, since CollapseFullPath would turn them into bogus local paths.
static std::string AbsoluteLayerPath(const std::string &filename)
{
  return CollapseFullPathOrURL(filename);
}

using namespace std;
using itksys::SystemTools;
using itksys::RegularExpression;
using itksys::Directory;


void WorkspaceAPI::ReadFromXMLFile(const char *proj_file)
{
  // Read the contents of the project from the file
  m_Registry.ReadFromXMLFile(proj_file);

  // Get the full name of the project file
  m_WorkspaceFilePath = SystemTools::CollapseFullPath(proj_file);

  // Get the directory in which the project will be saved
  m_WorkspaceFileDir = SystemTools::GetParentDirectory(m_WorkspaceFilePath);

  // Read the location where the file was saved initially
  m_WorkspaceSavedDir = m_Registry["SaveLocation"][""];

  // If the locations are different, we will attempt to find relative paths first
  m_Moved = (m_WorkspaceFileDir != m_WorkspaceSavedDir);
}

void WorkspaceAPI::SaveAsXMLFile(const char *proj_file)
{
  // Get the full name of the project file
  string proj_file_full = SystemTools::CollapseFullPath(proj_file);

  // Get the directory in which the project will be saved
  string project_dir = SystemTools::GetParentDirectory(proj_file_full.c_str());

  // Put version information - later versions may not be compatible
  m_Registry["Version"] << SNAPCurrentVersionReleaseDate;

  // Update the save location
  m_Registry["SaveLocation"] << project_dir;

  // Update all the paths
  this->SetAllLayerPathsToActualPaths();

  // Write the registry
  m_Registry.WriteToXMLFile(proj_file_full.c_str());

  // Update the internal values
  m_Moved = false;
  m_WorkspaceSavedDir = project_dir;
  m_WorkspaceFileDir = project_dir;
  m_WorkspaceFilePath = proj_file_full;
}

int WorkspaceAPI::GetNumberOfLayers() const
{
  // Unfortunately we have to count the folders each time we want to return the number
  // of layers. This is the unfortunate consequence of the lame way in which Registry
  // supports arrays of folders.
  int n_layers = 0;
  while(m_Registry.HasFolder(Registry::Key("Layers.Layer[%03d]", n_layers)))
    n_layers++;

  return n_layers;
}

int WorkspaceAPI::GetNumberOfMeshLayers() const
{
  int n_layers = 0;
  while (m_Registry.HasFolder(Registry::Key("MeshLayers.Layer[%03d]", n_layers)))
    n_layers++;

  return n_layers;
}

Registry &WorkspaceAPI::GetLayerFolder(int layer_index)
{
  string key = Registry::Key("Layers.Layer[%03d]", layer_index);
  return m_Registry.Folder(key);
}

Registry &WorkspaceAPI::GetMeshLayerFolder(int layer_index)
{
  string key = Registry::Key("MeshLayers.Layer[%03d]", layer_index);
  if (!m_Registry.HasFolder(key))
    throw IRISException("Mesh layer folder %s does not exist", key.c_str());

  return m_Registry.Folder(key);
}

Registry &WorkspaceAPI::GetLayerFolder(const string &layer_key)
{
  if(!layer_key.length() || !m_Registry.HasFolder(layer_key))
    throw IRISException("Layer folder %s does not exist", layer_key.c_str());
  return m_Registry.Folder(layer_key);
}

Registry &WorkspaceAPI::GetMeshLayerFolder(const string &layer_key)
{
  return GetLayerFolder(layer_key);
}


bool WorkspaceAPI::IsKeyValidLayer(const string &key)
{
  RegularExpression re("Layers.Layer\\[[0-9]+\\]");
  if(!re.find(key))
    return false;

  if(!m_Registry.HasFolder(key))
    return false;

  Registry &folder = m_Registry.Folder(key);

  return folder.HasEntry("AbsolutePath") && folder.HasEntry("Role");
}

bool WorkspaceAPI::IsKeyValidMeshLayer(const std::string &key)
{
  RegularExpression re("MeshLayers.Layer\\[[0-9]+\\]");
  if (!re.find(key))
    return false;

  if (!m_Registry.HasFolder(key))
    return false;

  Registry &meshLayer = m_Registry.Folder(key);

  if (!meshLayer.HasFolder("MeshTimePoints"))
    return false;

  Registry &tpMeshes = meshLayer.Folder("MeshTimePoints");

  // Get a list of time points
  auto tpList = tpMeshes.FindFoldersFromPattern("TimePoint\\[[0-9]+\\]");
  if (tpList.size() <= 0)
    return false;

  for (auto &tpKey : tpList)
    {
    Registry &tpMesh = tpMeshes.Folder(tpKey);

    // All time points should have at least one polydata file
    auto polyList = tpMesh.FindFoldersFromPattern("PolyData\\[[0-9]+\\]");
    if (polyList.size() <= 0)
      return false;

    for (auto &polyKey : polyList)
      {
      Registry &polyData = tpMesh.Folder(polyKey);

      if (!polyData.HasEntry("AbsolutePath") || !polyData.HasEntry("Format"))
        return false;
      }
    }

  return true;
}

void WorkspaceAPI::ReadLayerImage(GuidedNativeImageIO *io, const string &filename,
                                  Registry &hints, bool header_only) const
{
  // A layer loaded from a URL keeps the URL in the workspace. Download it
  // (or find it in the cache) and read the local copy, which is deleted
  // after reading unless it is in the cache
  RemoteDownload download;
  string local = filename;
  if(IsRemoteImageURL(filename))
    {
    download = DownloadRemoteFile(filename, m_RemoteIOContext);
    local = download.GetPath();
    }

  if(header_only)
    io->ReadNativeImageHeader(local.c_str(), hints);
  else
    io->ReadNativeImage(local.c_str(), hints);
}

string WorkspaceAPI::GetLayerActualPath(Registry &folder)
{
  // Get the filenames for the layer
  string layer_file_full = folder["AbsolutePath"][""];

  // If the project has moved, try finding a relative location, the same way
  // ITK-SNAP does when it opens the workspace
  if(m_Moved)
    layer_file_full = IRISApplication::GetMovedFilePath(
          m_WorkspaceSavedDir, m_WorkspaceFileDir, layer_file_full);

  // Return the file - no guarantee that it exists...
  return layer_file_full;
}

std::string
WorkspaceAPI
::GetMeshLayerPolyDataPath(const std::string &folder, unsigned int tp, unsigned int polyId)
{
  std::string ret = "";

  if (!m_Registry.HasFolder(folder))
    return ret;

  Registry &layerFolder = m_Registry.Folder(folder);

  std::string targetKey = Registry::Key("MeshTimePoints.TimePoint[%03d].PolyData[%03d]",
                                        tp, polyId);

  if (layerFolder.HasFolder(targetKey))
    {
    Registry &polyData = layerFolder.Folder(targetKey);
    ret = polyData.Entry("AbsolutePath")[""];
    }
  else
    throw IRISException("Target object %s does not exist", targetKey.c_str());

  return ret;
}

unsigned int
WorkspaceAPI
::AddMeshPolyData(std::string &layer_key, unsigned int tp, std::string &filename)
{
  Registry &layer = m_Registry.Folder(layer_key);
  std::string tpMeshKey = Registry::Key("MeshTimePoints.TimePoint[%03d]", tp);

  bool tpExist = layer.HasFolder(tpMeshKey);
  Registry &tpMesh = layer.Folder(tpMeshKey);
  if (!tpExist)
    tpMesh["TimePoint"] = to_string(tp);

  auto polyKeyList = tpMesh.FindFoldersFromPattern("PolyData[\\[0-9]+\\]");
  auto newPolyId = polyKeyList.size();
  auto targetKey = Registry::Key("PolyData[%03d]", newPolyId);

  Registry &polyData = tpMesh.Folder(targetKey);
  polyData["AbsolutePath"] = filename;

  size_t dotInd = filename.find_last_of(".");
  string ext = (dotInd != string::npos) ? filename.substr(dotInd + 1) : "";
  GuidedMeshIO::FileFormat fmtEnum = GuidedMeshIO::GetFormatByExtension(ext);
  GuidedMeshIO::SetFileFormat(polyData, fmtEnum);

  return newPolyId;
}

void WorkspaceAPI::SetAllLayerPathsToActualPaths()
{
  for(int i = 0; i < this->GetNumberOfLayers(); i++)
    {
    Registry &folder = this->GetLayerFolder(i);
    folder["AbsolutePath"] << this->GetLayerActualPath(folder);
    }
}

Registry *WorkspaceAPI::GetLayerIOHints(Registry &folder)
{
  // Load the IO hints for the image from the project - but only if this
  // folder is actually present (otherwise some projects from before 2016
  // will not load hints)
  Registry *io_hints = NULL;
  if(folder.HasFolder("IOHints"))
    io_hints = &folder.Folder("IOHints");
  return io_hints;
}

void WorkspaceAPI::PrintLayerList(std::ostream &os, const string &line_prefix)
{
  // Iterate over all the layers stored in the workspace
  int n_layers = this->GetNumberOfLayers();
  int n_mesh_layers = this->GetNumberOfMeshLayers();

  // Use a formatted table
  FormattedTable table(5);

  // Print the header information
  table << "Layer" << "Role" << "Nickname" << "Filename" << "Tags";

  // Load all of the layers in the current project
  for(int i = 0; i < n_layers; i++)
    {
    // Copy the folder corresponding to the layer - to avoid modifying the original
    Registry f_layer = this->GetLayerFolder(i);

    // Get the role
    string role = f_layer["Role"][""];
    role = role.substr(0,role.find("Role"));

    // Use the %03d formatting for layer numbers, to match that in the registry
    char ifmt[16];
    snprintf(ifmt, 16, "%03d", i);

    // Print the layer information
    table
        << ifmt
        << role
        << f_layer["LayerMetaData.CustomNickName"][""]
        << this->GetLayerActualPath(f_layer)
        << f_layer["Tags"][""];
    }

  table.Print(os, line_prefix);

  // Print mesh layers
  if (n_mesh_layers <= 0)
    return;

  FormattedTable meshTable(5);
  meshTable << "Mesh_Layer" << "Nickname" << "Tags" << "Timepoint" << "Polydata_File" ;

  for (int i = 0; i < n_mesh_layers; ++i)
    {
    Registry &meshLayer = this->GetMeshLayerFolder(i);
    Registry &tpMeshes = meshLayer.Folder("MeshTimePoints");
    auto tpMeshKeyList = tpMeshes.FindFoldersFromPattern("TimePoint*");

    for (auto tpMeshKey : tpMeshKeyList)
      {
      Registry &tpMesh = tpMeshes.Folder(tpMeshKey);
      auto polyKeyList = tpMesh.FindFoldersFromPattern("PolyData*");
      for (auto polyKey : polyKeyList)
        {
        Registry &polyData = tpMesh.Folder(polyKey);

        // Use the %03d formatting for layer numbers, to match that in the registry
        string key = Registry::Key("%03d", i);
        meshTable << key
                  << meshLayer["NickName"][""]
                  << meshLayer["Tags"][""]
                  << tpMeshKey
                  << polyData["AbsolutePath"][""];
        }
      }
    }

  os << std::endl;
  meshTable.Print(os, line_prefix);
}

int WorkspaceAPI::GetNumberOfAnnotations()
{
  return m_Registry["Annotations.Annotations.ArraySize"][0];
}

Registry & WorkspaceAPI::GetAnnotationFolder(int annot_index)
{
  string key = Registry::Key("Annotations.Annotations.Element[%d]", annot_index);
  return m_Registry.Folder(key);
}

#include "ImageAnnotationData.h"

void WorkspaceAPI::PrintAnnotationList(std::ostream &os, const string &line_prefix)
{
  // Annotations are lightweight, so we can using existing API to load them
  SmartPtr<ImageAnnotationData> iad = ImageAnnotationData::New();
  Registry f_annot = m_Registry.Folder("Annotations");
  iad->LoadAnnotations(f_annot);

  // Use a formatted table
  FormattedTable table(4);

  // Print the header information
  table << "Annotation" << "Kind" << "Center" << "Tags";

  // Iterate
  int i = 0;
  for(ImageAnnotationData::AnnotationConstIterator it = iad->GetAnnotations().begin();
      it != iad->GetAnnotations().end(); it++, i++)
    {
    annot::AbstractAnnotation *ann = *it;
    annot::AnnotationType type = ann->GetType();
    table
        << i
        << (type==annot::LANDMARK ? "Landmark" : "LineSegment")
        << ann->GetCenter()
        << ann->GetTags().ToString();
    }

  table.Print(os, line_prefix);
}

std::list<std::string> WorkspaceAPI::FindLayersByTag(const string &tag)
{
  // Iterate over all the layers stored in the workspace
  int n_layers = this->GetNumberOfLayers();

  // Matching layers
  std::list<std::string> matches;

  // Load all of the layers in the current project
  for(int i = 0; i < n_layers; i++)
    {
    // Get the key of the layer
    string key = Registry::Key("Layers.Layer[%03d]", i);
    Registry &f = m_Registry.Folder(key);

    // Get the tags in this layer
    StringSet tags = WorkspaceAPI::GetTags(f);
    if(tags.find(tag) != tags.end())
      {
      matches.push_back(key);
      }
    }

  // Iterate over all mesh layers
  int n_mesh_layers = this->GetNumberOfMeshLayers();

  for (int i = 0; i < n_mesh_layers; ++i)
    {
    string key = Registry::Key("MeshLayers.Layer[%03d]", i);
    Registry &f = m_Registry.Folder(key);
    StringSet tags = WorkspaceAPI::GetTags(f);
    if (tags.find(tag) != tags.end())
      matches.push_back(key);
    }

  return matches;
}

std::list<unsigned int> WorkspaceAPI::FindTimePointByTag(const string &tag)
{
  // Iterate over all the timepoints stored in the workspace
  std::list<unsigned int> matches;

  if (!this->m_Registry.HasFolder("TimePointProperties.TimePoints"))
    {
      cout << "[WorkspaceAPI] workspace does not have time point properties folder" << endl;
      return matches;
    }

  Registry regTPP = this->m_Registry.Folder("TimePointProperties.TimePoints");
  unsigned int nt = regTPP["ArraySize"][0u];

  // Load all of the time points in the current project
  for(auto i = 1u; i <= nt; i++)
    {
    // Get the key of the time point
    string key = Registry::Key("TimePoint[%d]", i);

    Registry &f = regTPP.Folder(key);

    // Get the tags in this time point
    StringSet tags = WorkspaceAPI::GetTags(f);
    if(tags.find(tag) != tags.end())
      {
      matches.push_back(i);
      }
    }

  return matches;
}

std::list<unsigned int> WorkspaceAPI::FindTimePointByName(const string &name)
{
  // Iterate over all the timepoints stored in the workspace
  std::list<unsigned int> matches;

  if (!this->m_Registry.HasFolder("TimePointProperties.TimePoints"))
    {
      cout << "[WorkspaceAPI] workspace does not have time point properties folder" << endl;
      return matches;
    }

  Registry regTPP = this->m_Registry.Folder("TimePointProperties.TimePoints");
  unsigned int nt = regTPP["ArraySize"][0u];

  // Load all of the time points in the current project
  for(auto i = 1u; i <= nt; i++)
    {
    // Get the key of the time point
    string key = Registry::Key("TimePoint[%d]", i);

    Registry &f = regTPP.Folder(key);

    // Get the tags in this time point
    string nickname = f["Nickname"][""];
    if(nickname.compare(name) == 0)
      {
      matches.push_back(i);
      }
    }

  return matches;
}

void WorkspaceAPI::PrintTimePointList(std::ostream &os, const string &line_prefix)
{
  // Iterate over all the layers stored in the workspace
  if (!this->m_Registry.HasFolder("TimePointProperties.TimePoints"))
    {
      cout << "[WorkspaceAPI] workspace does not have time point properties folder" << endl;
      return;
    }

  Registry regTPP = this->m_Registry.Folder("TimePointProperties.TimePoints");
  unsigned int nt = regTPP["ArraySize"][0u];

  // Use a formatted table
  FormattedTable table(3);

  // Print the header information
  table << "TimePoint" << "Nickname" << "Tags";

  // Load all of the time points in the current project
  for(auto i = 1u; i <= nt; i++)
    {
    // Get the key of the time point
    string key = Registry::Key("TimePoint[%d]", i);

    Registry &f = regTPP.Folder(key);

    // Get the role
    string nickname = f["Nickname"][""];

    // Use the %03d formatting for layer numbers, to match that in the registry
    char ifmt[16];
    snprintf(ifmt, 16, "%03d", i);

    // Print the layer information
    table
        << i
        << f["Nickname"][""]
        << f["Tags"][""];
    }

  table.Print(os, line_prefix);
}



void WorkspaceAPI::ListLayerFilesForTag(const string &tag, ostream &sout, const string &prefix)
{
  // Iterate over all the layers stored in the workspace
  int n_layers = this->GetNumberOfLayers();

  // Load all of the layers in the current project
  for(int i = 0; i < n_layers; i++)
    {
    // Copy the folder corresponding to the layer - to avoid modifying the original
    Registry &f_layer = this->GetLayerFolder(i);

    // Get the tags for this folder
    set<string> tags = this->GetTags(f_layer);

    // Find the tag
    if(tags.find(tag) != tags.end())
      {
      // Print the filename of this layer
      sout << prefix << this->GetLayerActualPath(f_layer) << endl;
      }
    }
}

WorkspaceAPI::StringSet WorkspaceAPI::GetTags(Registry &folder)
{
  set<string> tagset;
  if(folder.HasEntry("Tags"))
    {
    istringstream iss(folder["Tags"][""]);
    string tag;
    while(getline(iss,tag,','))
      tagset.insert(tag);
    }

  return tagset;
}

void WorkspaceAPI::PutTags(Registry &folder, const StringSet &tags)
{
  ostringstream oss;
  for(set<string>::const_iterator it = tags.begin(); it != tags.end(); ++it)
    {
    if(it->find(',') != string::npos)
      throw IRISException("Commas are not allowed in tags. Offending tag: %s", it->c_str());

    if(it != tags.begin())
      oss << ",";
    oss << *it;
    }
  folder["Tags"] << oss.str();
}

void WorkspaceAPI::AddTag(Registry &folder, const string &newtag)
{
  set<string> tags = this->GetTags(folder);
  tags.insert(newtag);
  this->PutTags(folder, tags);
}

void WorkspaceAPI::RemoveTag(Registry &folder, const string &tag)
{
  set<string> tags = this->GetTags(folder);
  tags.erase(tag);
  this->PutTags(folder, tags);
}

void WorkspaceAPI::ScrubTag(Registry &folder, const string &tag)
{
  // Go over all subfolders of the given folder, recursively
  Registry::StringListType keys;
  folder.GetFolderKeys(keys);
  for(Registry::StringListType::const_iterator it = keys.begin(); it != keys.end(); ++it)
    this->ScrubTag(folder.Folder(*it), tag);

  // Do we have a tag entry
  if(folder.HasEntry("Tags"))
    this->RemoveTag(folder, tag);
}

void WorkspaceAPI::FindTag(Registry &folder, const string &tag, StringList &found_keys, const string &prefix)
{
  // Go over all subfolders of the given folder, recursively
  Registry::StringListType keys;
  folder.GetFolderKeys(keys);
  for(Registry::StringListType::const_iterator it = keys.begin(); it != keys.end(); ++it)
    this->FindTag(folder.Folder(*it), tag, found_keys, (prefix.length() ? prefix + "." + *it : *it));

  // Do we have a tag entry
  if(folder.HasEntry("Tags"))
    {
    set<string> tags = this->GetTags(folder);
    if(tags.find(tag) != tags.end())
      {
      found_keys.push_back(prefix);
      }
    }
}

string WorkspaceAPI::FindFolderForUniqueTag(const string &tag)
{
  list<string> found_keys;
  this->FindTag(m_Registry, tag, found_keys, "");
  if(found_keys.size() == 0)
    throw IRISException("No folders with tag %s found in the workspace", tag.c_str());
  else if(found_keys.size() > 1)
    throw IRISException("Multiple folders with tag %s found in the workspace", tag.c_str());

  return found_keys.back();
}

string WorkspaceAPI::FindLayerByRole(const string &role, int pos_in_role)
{
  // Iterate over all the layers stored in the workspace
  int n_layers = this->GetNumberOfLayers();

  // Direction in which we traverse the layers
  int start = (pos_in_role >= 0) ? 0 : n_layers - 1;
  int end = (pos_in_role >= 0) ? n_layers : 0;
  int step = (pos_in_role >= 0) ? 1 : -1;

  // The role counter - how many have we seen for the specified role
  int role_count = (pos_in_role >= 0) ? 0 : 1;

  // Load all of the layers in the current project
  for(int i = start; i != end; i += step)
    {
    // Get the folder corresponding to the layer
    Registry &f_layer = this->GetLayerFolder(i);

    // Is this the correct role?
    string l_role = f_layer["Role"][""];
    if(l_role == role
       || (role == "AnatomicalRole" && (l_role == "MainRole" || l_role == "OverlayRole"))
       || (role == "AnyRole"))
      {
      if(role_count == abs(pos_in_role))
        return Registry::Key("Layers.Layer[%03d]", i);
      else
        role_count++;
      }
    }

  // We got to the end and have not found this role. That's a problem. We will
  // return an empty string
  return string();
}

string WorkspaceAPI::FindMeshLayerById(int id)
{
  string targetKey = Registry::Key("MeshLayers.Layer[%03d]", id);
  if (m_Registry.HasFolder(targetKey))
    return targetKey;

  return "";
}

string WorkspaceAPI::LayerSpecToKey(const string &layer_spec)
{
  // Basic pattern (001)
  RegularExpression reNum("^([0-9]+)$");

  // String:Number pattern (A:-2)
  RegularExpression reStrNum("^([a-zA-Z]+):(-*[0-9]+)$");

  // Test for the numerical pattern
  if(reNum.find(layer_spec.c_str()))
    {
    int layer_index = atoi(reNum.match(1).c_str());
    string key = Registry::Key("Layers.Layer[%03d]", layer_index);
    if(m_Registry.HasFolder(key))
      return key;
    }

  // Test for 'main' or 'M'
  else if(layer_spec == "M" || layer_spec == "m" || layer_spec == "main")
    {
    string key = this->FindLayerByRole("MainRole", 0);
    if(key.length() && m_Registry.HasFolder(key))
      return key;
    }

  // Test for 'seg' or 'S'
  else if(layer_spec == "S" || layer_spec == "s" || layer_spec == "seg")
    {
    string key = this->FindLayerByRole("SegmentationRole", 0);
    if(key.length() && m_Registry.HasFolder(key))
      return key;
    }

  // Test for 'overlay' or 'O'
  else if(reStrNum.find(layer_spec.c_str()))
    {
    string str_spec = reStrNum.match(1);
    string str_spec_upper;
    std::transform(str_spec.begin(), str_spec.end(),
                   std::back_inserter(str_spec_upper),::toupper);

    int index = atoi(reStrNum.match(2).c_str());
    if(str_spec == "A" || str_spec == "a" || str_spec == "anat")
      {
      string key = this->FindLayerByRole("AnatomicalRole", index);
      if(key.length() && m_Registry.HasFolder(key))
        return key;
      }
    else if(str_spec == "O" || str_spec == "o" || str_spec == "overlay")
      {
      string key = this->FindLayerByRole("OverlayRole", index);
      if(key.length() && m_Registry.HasFolder(key))
        return key;
      }
    else if(str_spec_upper == "MESH")
      {
      string key = this->FindMeshLayerById(index);
      if(key.length() && m_Registry.HasFolder(key))
        return key;
      }
    }

  throw IRISException("Layer specification %s not found in workspace", layer_spec.c_str());
}

string WorkspaceAPI::GetMainLayerKey()
{
  return this->LayerSpecToKey("M");
}

void WorkspaceAPI::UpdateMainLayerFieldsFromImage(Registry &main_layer_folder)
{
  string filename = main_layer_folder["AbsolutePath"][""];

  // Try reading the file. This is not strictly required to create a workspace but without
  // setting the image dimensions, older versions of SNAP will refuse to read some metadata
  // from project files, which is a problem
  // TODO: there has to be a way to supply some hints!
  SmartPtr<GuidedNativeImageIO> io = GuidedNativeImageIO::New();
  Registry hints;
  ReadLayerImage(io, filename, hints, true);
  Vector3i dims(0);
  for(int k = 0; k < io->GetIOBase()->GetNumberOfDimensions(); k++)
    dims[k] = io->GetIOBase()->GetDimensions(k);

  main_layer_folder["ProjectMetaData.Files.Grey.Dimensions"] << dims;
}

string WorkspaceAPI::AddLayer(string role, const string &filename)
{
  // Validity checks

  // May not have another layer in the main role
  if((role == "MainRole") && this->FindLayerByRole(role, 0).length() > 0)
    throw IRISException("A workspace cannot have more than one image in the %s role", role.c_str());

  // Interpret the anatomical role
  if(role == "AnatomicalRole")
    role = this->FindLayerByRole("MainRole", 0).length() > 0 ? "OverlayRole" : "MainRole";

  // May not add anything until the main image has been added
  if(role != "MainRole" && this->FindLayerByRole("MainRole", 0).length() == 0)
    throw IRISException("Cannot add image in %s role to a workspace without main image", role.c_str());

  // Append a bare-bones folder
  string key = Registry::Key("Layers.Layer[%03d]", this->GetNumberOfLayers());

  // Create a folder for this key
  Registry &folder = m_Registry.Folder(key);

  // Add the filename and role
  folder["AbsolutePath"] << AbsoluteLayerPath(filename);
  folder["Role"] << role;

  // If the role is 'main' then we need to write the dimensions of the image into projectmetadata
  if(role == "MainRole")
    this->UpdateMainLayerFieldsFromImage(folder);

  return key;
}

string WorkspaceAPI::SetLayer(string role, const string &filename)
{
  string key = this->FindLayerByRole(role, 0);

  // If this role does not already exist, we use the 'Add' functionality
  if(key.length() == 0)
    key = this->AddLayer(role, filename);

  // Otherwise, we trash the old folder associated with this role
  Registry &folder = m_Registry.Folder(key);
  folder.Clear();

  // Add the filename and role
  folder["AbsolutePath"] << AbsoluteLayerPath(filename);
  folder["Role"] << role;

  // If the role is 'main' then we need to write the dimensions of the image into projectmetadata
  if(role == "MainRole")
    this->UpdateMainLayerFieldsFromImage(folder);

  // Return the key
  return key;
}

string WorkspaceAPI::AddMeshLayer(const string &filename, unsigned int tp)
{
  // Main image has to be loaded already
  if (this->FindLayerByRole("MainRole", 0).length() == 0)
    throw IRISException("Cannot add mesh to a workspace without a main image!");

  if (tp < 1)
    throw IRISException("Time point value must start from 1! current: %d.", tp);

  // Append a mesh layer folder
  string key = Registry::Key("MeshLayers.Layer[%03d]", this->GetNumberOfMeshLayers());

  // Create a folder for this key
  Registry &meshLayer = m_Registry.Folder(key);
  meshLayer["MeshType"] << "StandaloneMesh";
  meshLayer["Nickname"] << "";
  meshLayer["Tags"] << "";

  // Create mesh time points
  Registry &tpMesh = meshLayer.Folder("MeshTimePoints");

  Registry &newTP = tpMesh.Folder(Registry::Key("TimePoint[%03d]", tp));
  newTP["TimePoint"] << tp;

  // Add the filename
  Registry &polyData = newTP.Folder("PolyData[000]"); // this method only support 1 poly
  polyData["AbsolutePath"] << AbsoluteLayerPath(filename);

  // Add format string from file extension
  size_t dotInd = filename.find_last_of(".");
  string ext = (dotInd != string::npos) ? filename.substr(dotInd + 1) : "";
  GuidedMeshIO::FileFormat fmtEnum = GuidedMeshIO::GetFormatByExtension(ext);
  GuidedMeshIO::SetFileFormat(polyData, fmtEnum);

  return key;
}

void WorkspaceAPI::WriteLayerContrastToRegistry(Registry &folder, int n, double *tarray, double *yarray)
{
  folder.Clear();
  folder["NumberOfControlPoints"] << n;
  for(int i = 0; i < n; i++)
    {
    Registry &sub = folder.Folder(Registry::Key("ControlPoint[%d]",i));
    sub["tValue"] << tarray[i];
    sub["xValue"] << yarray[i];
    }
}

void WorkspaceAPI::SetLayerNickname(const string &layer_key, const string &value)
{
  const char *target_key = IsKeyValidMeshLayer(layer_key) ?
        "NickName" : "LayerMetaData.CustomNickName";

  GetLayerFolder(layer_key)[target_key] << value;
}

void WorkspaceAPI::SetActiveSegmentationLayer(const string &layer_key)
{
  if(!IsKeyValidLayer(layer_key))
    throw IRISException("Invalid layer key %s", layer_key.c_str());

  if(GetLayerFolder(layer_key)["Role"][""] != std::string("SegmentationRole"))
    throw IRISException("Layer %s is not a segmentation layer", layer_key.c_str());

  // Only one layer may be marked as the active segmentation
  for(int i = 0; i < this->GetNumberOfLayers(); i++)
    GetLayerFolder(i).RemoveKeys("ActiveSegmentation");

  GetLayerFolder(layer_key)["ActiveSegmentation"] << true;
}

void WorkspaceAPI::SetLayerColormapPreset(const string &layer_key, const string &value)
{
  GetLayerFolder(layer_key)["LayerMetaData.DisplayMapping.ColorMap.Preset"] << value;
}

void WorkspaceAPI::SetLayerMultiComponentDisplay(const string &layer_key, const MultiChannelDisplayMode &mode)
{
  Registry &folder = GetLayerFolder(layer_key);
  mode.Save(folder.Folder("LayerMetaData.DisplayMapping"));
}

void WorkspaceAPI::RenameLayer(const string &layer_key, const string &new_filename, bool force)
{
  // Get the folder for this layer
  Registry &layer_folder = GetLayerFolder(layer_key);

  // Get the filename for this layer
  string fn_layer = this->GetLayerActualPath(layer_folder);

  // Get the desired filename for this layer
  string fn_new_full = SystemTools::CollapseFullPath(new_filename.c_str());

  // If the files are the same, generate an warning
  if(fn_layer == fn_new_full)
    {
    cerr << "Warning: attempt to rename a layer to itself" << endl;
    return;
    }

  // If the new file exists and force is off, do nothing
  if(SystemTools::FileExists(fn_new_full) && !force)
    {
    throw IRISException("Cannot rename file %s as %s because an existing file will be overwritten",
                        fn_layer.c_str(), fn_new_full.c_str());
    }

  // Read and write the file
  Registry io_hints, *layer_io_hints;
  if((layer_io_hints = this->GetLayerIOHints(layer_folder)))
    io_hints.Update(*layer_io_hints);

  // Create a native image IO object for this image
  SmartPtr<GuidedNativeImageIO> io = GuidedNativeImageIO::New();

  // Load the header of the image and the image data
  ReadLayerImage(io, fn_layer, io_hints);

  // Save the layer as nee image. Since we are saving as a NIFTI, we don't need to
  // provide any hints
  Registry dummy_hints;
  io->SaveNativeImage(fn_new_full.c_str(), dummy_hints);

  // Update the layer folder with the new path
  layer_folder["AbsolutePath"] << fn_new_full;

  // There are no hints necessary for NIFTI
  layer_folder.Folder("IOHints").Clear();
}

void WorkspaceAPI::SetLayerContrastToLinear(const string &layer_key, double t0, double t1)
{
  // Get the folder containing the curve
  Registry &layer_folder = GetLayerFolder(layer_key);
  Registry &contrast_folder = layer_folder.Folder("LayerMetaData.DisplayMapping.Curve");
  contrast_folder.Clear();

  // Set up the control points
  double tarray[3], yarray[3];
  tarray[0] = t0;               yarray[0] = 0.0;
  tarray[1] = (t1 + t0) / 2.0;  yarray[1] = 0.5;
  tarray[2] = t1;               yarray[2] = 1.0;

  // Write to the folder
  this->WriteLayerContrastToRegistry(contrast_folder, 3, tarray, yarray);
}

void WorkspaceAPI::SetLabels(const string &label_file)
{
  // Get the main layer
  Registry &main = m_Registry.Folder(this->GetMainLayerKey());

  // Get the subfolder that corresponds to the labels
  Registry &label_reg = main.Folder("ProjectMetaData.IRIS.LabelTable");

  // Load the label descriptions
  SmartPtr<ColorLabelTable> clt = ColorLabelTable::New();
  clt->LoadFromFile(label_file.c_str());

  // Create a registry for the labels
  label_reg.Clear();
  clt->SaveToRegistry(label_reg);
}

void WorkspaceAPI::AddLabels(const string &label_file, int offset, const string &rename_pattern)
{
  // Get the main layer
  Registry &main = m_Registry.Folder(this->GetMainLayerKey());

  // Read the existing labels
  SmartPtr<ColorLabelTable> clt = ColorLabelTable::New();
  clt->LoadFromRegistry(main.Folder("ProjectMetaData.IRIS.LabelTable"));

  // Load the additional labels
  SmartPtr<ColorLabelTable> delta = ColorLabelTable::New();
  delta->LoadFromFile(label_file.c_str());

  // Loop over the additional labels
  const ColorLabelTable::ValidLabelMap &valmap = delta->GetValidLabels();
  for(ColorLabelTable::ValidLabelConstIterator it = valmap.begin(); it != valmap.end(); it++)
    {
    if(it->first > 0)
      {
      ColorLabel cl = it->second;
      char buffer[1024];
      snprintf(buffer, 1024, rename_pattern.c_str(), cl.GetLabel());
      cl.SetLabel(buffer);
      clt->SetColorLabel(it->first + offset, cl);
      }
    }

  // Store the new labels
  clt->SaveToRegistry(main.Folder("ProjectMetaData.IRIS.LabelTable"));
}

void WorkspaceAPI::ClearLabels()
{
  // Get the main layer
  Registry &main = m_Registry.Folder(this->GetMainLayerKey());

  // Read the existing labels
  SmartPtr<ColorLabelTable> clt = ColorLabelTable::New();
  clt->RemoveAllLabels();

  // Clear the label table
  clt->SaveToRegistry(main.Folder("ProjectMetaData.IRIS.LabelTable"));
}

const Registry &WorkspaceAPI::GetRegistry() const
{
  return m_Registry;
}

Registry &WorkspaceAPI::GetRegistry()
{
  return m_Registry;
}

Registry &WorkspaceAPI::GetFolder(const string &key)
{
  return m_Registry.Folder(key);
}

bool WorkspaceAPI::HasFolder(const string &key)
{
  return m_Registry.HasFolder(key);
}

string WorkspaceAPI::GetWorkspaceActualDirectory() const
{
  return m_WorkspaceFileDir;
}

string WorkspaceAPI::GetTempDirName()
{
#ifdef WIN32
  char tempDir[_MAX_PATH + 1] = "";
  char tempFile[_MAX_PATH + 1] = "";

  // First call return a directory only
  DWORD length = GetTempPathA(_MAX_PATH+1, tempDir);
  if(length <= 0 || length > _MAX_PATH)
    throw IRISException("Unable to create temporary directory");

  // This will create a unique file in the temp directory
  if (0 == GetTempFileNameA(tempDir, "alfabis", 0, tempFile))
    throw IRISException("Unable to create temporary directory");

  // We use the filename to create a directory
  string dir = tempFile;
  dir += "_d";

  return dir;

#else
  char tmp_template[4096];
  strcpy(tmp_template, "/tmp/alfabis_XXXXXX");
  string tmpdir = mkdtemp(tmp_template);
  return tmpdir;
#endif
}

#include "AllPurposeProgressAccumulator.h"

/** Read a mesh of a workspace from a local file, as ITK-SNAP does when it opens it */
static vtkSmartPointer<vtkPolyData> ReadMeshFile(const string &filename, Registry &folder)
{
  // The format is stored with the mesh, or else is told by the extension
  GuidedMeshIO::FileFormat fmt =
      folder["Format"].GetEnum(GuidedMeshIO::GetEnumFileFormat(), GuidedMeshIO::FORMAT_COUNT);
  if(fmt == GuidedMeshIO::FORMAT_COUNT)
    fmt = GuidedMeshIO::GetFormatByExtension(SystemTools::GetFilenameLastExtension(filename));

  std::unique_ptr<AbstractMeshIODelegate> delegate(AbstractMeshIODelegate::GetDelegate(fmt));
  vtkSmartPointer<vtkPolyData> mesh;
  if(delegate)
    mesh = delegate->ReadPolyData(filename.c_str());
  if(!mesh || mesh->GetNumberOfPoints() == 0)
    throw IRISException("Unable to read mesh %s", filename.c_str());
  return mesh;
}

/**
 * The MD5 hash of what makes up a mesh: its points, its cells and the names
 * and values of its point and cell arrays
 */
static string GetMeshMD5Hash(vtkPolyData *mesh)
{
  itksysMD5 *md5 = itksysMD5_New();
  itksysMD5_Initialize(md5);
  auto append = [md5](vtkDataArray *array)
    {
    if(array && array->GetNumberOfValues() > 0)
      itksysMD5_Append(md5, (const unsigned char *) array->GetVoidPointer(0),
                       (int) (array->GetNumberOfValues() * array->GetDataTypeSize()));
    };

  if(mesh->GetPoints())
    append(mesh->GetPoints()->GetData());

  for(vtkCellArray *cells : { mesh->GetVerts(), mesh->GetLines(), mesh->GetPolys(), mesh->GetStrips() })
    {
    // The cells as a list of sizes and point ids, whatever way they are stored
    vtkNew<vtkIdTypeArray> legacy;
    if(cells)
      cells->ExportLegacyFormat(legacy);
    append(legacy);
    }

  for(vtkDataSetAttributes *data : { (vtkDataSetAttributes *) mesh->GetPointData(),
                                     (vtkDataSetAttributes *) mesh->GetCellData() })
    for(int i = 0; i < data->GetNumberOfArrays(); i++)
      if(vtkDataArray *array = data->GetArray(i))
        {
        string name = array->GetName() ? array->GetName() : "";
        itksysMD5_Append(md5, (const unsigned char *) name.c_str(), (int) name.size());
        append(array);
        }

  char hex_code[33];
  hex_code[32] = 0;
  itksysMD5_FinalizeHex(md5, hex_code);
  itksysMD5_Delete(md5);
  return hex_code;
}

void WorkspaceAPI::ExportWorkspace(const char *new_workspace,
                                   CommandType *cmd_progress,
                                   bool scramble_filenames,
                                   const std::string &data_subdir,
                                   bool keep_files) const
{
  // Create a progress tracker
  SmartPtr<TrivalProgressSource> progress = TrivalProgressSource::New();
  if(cmd_progress)
    {
    progress->AddObserver(itk::StartEvent(), cmd_progress);
    progress->AddObserver(itk::ProgressEvent(), cmd_progress);
    progress->AddObserver(itk::EndEvent(), cmd_progress);
    }

  // Duplicate the workspace data
  WorkspaceAPI wsexp = (*this);

  // Convert to absolute path (because project will use absolute path)
  string ws_file_full = SystemTools::CollapseFullPath(new_workspace);

  // Get the directory in which the images and meshes will be saved
  string wsdir = SystemTools::GetParentDirectory(ws_file_full.c_str());
  if(data_subdir.size())
    wsdir += "/" + data_subdir;
  if(!SystemTools::MakeDirectory(wsdir))
    throw IRISException("Unable to create directory %s", wsdir.c_str());

  // A file to export: an image layer, or one of the files of a mesh layer (a
  // mesh layer has a file for each time point, or several)
  struct ExportFile
  {
    // The folder that has the file's path
    Registry *folder;

    // The (possibly moved) absolute filename or URL
    string source;

    // The name of the exported file, and the prefix with the layer number,
    // which it gets if the name alone is not unique or names are scrambled
    string prefix, name;

    // Whether the file is copied as it is, and not read and saved again
    bool copy;
  };
  std::vector<ExportFile> images, meshes;

  // The file's name without the path, also for a URL
  auto name_of = [](const string &fn)
    { return IsRemoteImageURL(fn) ? RemoteFilenameFromURL(fn) : SystemTools::GetFilenameName(fn); };

  // List the image layers
  for(int i = 0; i < wsexp.GetNumberOfLayers(); i++)
    {
    ExportFile f;
    f.folder = &wsexp.GetLayerFolder(i);
    f.source = wsexp.GetLayerActualPath(*f.folder);
    f.prefix = Registry::Key("layer_%03d_", i);
    string fn_name = name_of(f.source);
    string fn_base = StripFilenameExtension(fn_name), fn_ext = fn_name.substr(fn_base.size());

    // Can the file be copied as it is? Only if the whole image is in it. The
    // format is the one in the layer's hints, or else is told by the name
    f.copy = false;
    if(keep_files)
      {
      typedef GuidedNativeImageIO IO;
      Registry *hints = wsexp.GetLayerIOHints(*f.folder);
      IO::FileFormat fmt = hints ? IO::GetFileFormat(*hints) : IO::FORMAT_COUNT;
      if(fmt == IO::FORMAT_COUNT)
        fmt = IO::GuessFormatForFileName(fn_name, false);
      string ext = SystemTools::LowerCase(fn_ext);
      f.copy =
          fmt == IO::FORMAT_NIFTI || fmt == IO::FORMAT_GIPL || fmt == IO::FORMAT_MINC ||
          fmt == IO::FORMAT_VOXBO_CUB || fmt == IO::FORMAT_VTK || fmt == IO::FORMAT_VTI ||
          (fmt == IO::FORMAT_MHA && ext == ".mha") ||
          ((fmt == IO::FORMAT_NRRD || fmt == IO::FORMAT_NRRD_SEQ) && ext.find(".nrrd") != string::npos);
      }

    // A scrambled name is the hash of the image, which is set when it is read
    f.name = (scramble_filenames ? string() : fn_base) + (f.copy ? fn_ext : string(".nii.gz"));
    images.push_back(f);
    }

  // List the files of the mesh layers
  for(int i = 0; i < wsexp.GetNumberOfMeshLayers(); i++)
    {
    Registry &f_tps = wsexp.GetMeshLayerFolder(i).Folder("MeshTimePoints");
    Registry::StringListType tp_keys;
    f_tps.GetFolderKeys(tp_keys);
    for(const auto &tp_key : tp_keys)
      {
      Registry &f_tp = f_tps.Folder(tp_key);
      for(int j = 0; f_tp.HasFolder(Registry::Key("PolyData[%03d]", j)); j++)
        {
        ExportFile f;
        f.folder = &f_tp.Folder(Registry::Key("PolyData[%03d]", j));
        f.source = wsexp.GetLayerActualPath(*f.folder);
        f.prefix = Registry::Key("mesh_%03d_tp%03d_%03d", i, f_tp["TimePoint"][0], j);
        f.copy = keep_files;

        // A mesh that is copied keeps its extension, and one that is saved
        // again is a VTK file. A scrambled name is the prefix and the hash of
        // the mesh, which is set when it is read
        string fn_name = name_of(f.source);
        string fn_ext = f.copy ? SystemTools::GetFilenameLastExtension(fn_name) : string(".vtk");
        f.name = (scramble_filenames ? string() : "_" + SystemTools::GetFilenameWithoutLastExtension(fn_name))
                 + fn_ext;
        meshes.push_back(f);
        }
      }
    }

  // When files are kept as they are, they keep their names where they can.
  // Only the files whose names are not unique (case does not count on some
  // filesystems) get the prefix
  if(keep_files && !scramble_filenames)
    {
    std::map<string, int> n_uses;
    for(auto *list : { &images, &meshes })
      for(auto &f : *list)
        n_uses[SystemTools::LowerCase(f.name.substr(list == &meshes ? 1 : 0))]++;
    for(auto &f : images)
      if(n_uses[SystemTools::LowerCase(f.name)] == 1)
        f.prefix.clear();
    for(auto &f : meshes)
      if(n_uses[SystemTools::LowerCase(f.name.substr(1))] == 1)
        {
        f.prefix.clear();
        f.name = f.name.substr(1);
        }
    }

  // Report progress
  progress->StartProgress(images.size() + meshes.size());

  // Export the files
  for(auto *list : { &images, &meshes })
    for(auto &f : *list)
      {
      // A file given by a URL is downloaded (or found in the cache). The local
      // copy is deleted when we are done with it, unless it is in the cache
      RemoteDownload download;
      string fn_local = f.source;
      if(IsRemoteImageURL(f.source))
        {
        download = DownloadRemoteFile(f.source, m_RemoteIOContext);
        fn_local = download.GetPath();
        }

      // An image is read if it is saved as NIFTI or its hash is needed
      bool is_image = (list == &images);
      SmartPtr<GuidedNativeImageIO> io = GuidedNativeImageIO::New();
      if(is_image && (!f.copy || scramble_filenames))
        {
        Registry io_hints, *layer_io_hints;
        if((layer_io_hints = wsexp.GetLayerIOHints(*f.folder)))
          io_hints.Update(*layer_io_hints);
        ReadLayerImage(io, fn_local, io_hints);
        }

      // Report progress
      progress->AddProgress(0.5);

      // A mesh is read if it is saved as VTK
      vtkSmartPointer<vtkPolyData> mesh;
      if(!is_image && !f.copy)
        mesh = ReadMeshFile(fn_local, *f.folder);

      // Use the hash of the image or mesh data as the scrambled name
      if(is_image && scramble_filenames)
        f.name = io->GetNativeImageMD5Hash() + f.name;
      else if(mesh && scramble_filenames)
        f.name = "_" + GetMeshMD5Hash(mesh) + f.name;

      string fn_new = wsdir + "/" + f.prefix + f.name;
      if(f.copy)
        {
        // Copy the file. For an image, the hints still apply to the copy
        if(!SystemTools::CopyFileAlways(fn_local, fn_new))
          throw IRISException("Unable to copy %s to %s", f.source.c_str(), fn_new.c_str());
        }
      else if(mesh)
        {
        // Save the mesh there as binary VTK, since text does not store NaNs
        // reliably, and the workspace must say that the format has changed
        Registry format;
        GuidedMeshIO::SetFileFormat(format, GuidedMeshIO::FORMAT_VTK);
        GuidedMeshIO().SaveMesh(fn_new.c_str(), format, mesh, true);
        GuidedMeshIO::SetFileFormat(*f.folder, GuidedMeshIO::FORMAT_VTK);
        }
      else
        {
        // Save the layer there. Since we are saving as a NIFTI, we don't need
        // to provide any hints
        Registry dummy_hints;
        io->SaveNativeImage(fn_new.c_str(), dummy_hints);
        f.folder->Folder("IOHints").Clear();
        }

      // Update the folder with the new path
      (*f.folder)["AbsolutePath"] << fn_new;

      // Report progress
      progress->AddProgress(0.5);
      }

  // The paths are all in the new place, so they should be written as they are
  wsexp.m_Moved = false;

  // Write the updated project
  wsexp.SaveAsXMLFile(new_workspace);

  // Report progress
  progress->EndProgress();
}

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
