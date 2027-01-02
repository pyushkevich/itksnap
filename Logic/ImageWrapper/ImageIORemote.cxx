#include "ImageIORemote.h"
#include "AbstractProgressDelegate.h"
#include "AbstractSSHAuthDelegate.h"
#include "RemoteFileCache.h"
#include "SNAPFeatures.h"
#include "SystemInterface.h"
#include "UIReporterDelegates.h"
#include <itksys/Directory.hxx>
#include <itksys/SystemTools.hxx>
#include <vector>

#if SNAP_WITH_SSH
#  include "SCPRemoteImageSource.h"
#  include "SSHConnectionPool.h"
#endif

#if SNAP_WITH_REMOTE_IO
#  include "FlywheelRemoteImageSource.h"
#  include "HTTPRemoteImageSource.h"
#endif

#ifdef _WIN32
#  include <windows.h>
#else
#  include <unistd.h>
#endif


// -----------------------------------------------------------------------
//  DownloadTempDir, RemoteDownload
// -----------------------------------------------------------------------

DownloadTempDir::DownloadTempDir(const char *prefix)
{
  std::string base = SystemInterface::GetSystemInfoDelegate()->GetTempDirectory();
  if (base.empty())
    throw IRISException("SystemInfoDelegate::GetTempDirectory() returned an empty path");

#ifdef _WIN32
  // GetTempFileName() creates an empty file, and its name is only unique while that
  // file exists. The directory is named after the file, and may exist already: another
  // process may have been given the same name before, or left the directory behind. In
  // that case try another name. The files are kept until the end, because the names come
  // from the clock and the next one could be the same again.
  std::vector<std::string> files;
  std::string dir;
  DWORD error = ERROR_SUCCESS;
  for (int attempt = 0; attempt < 100 && m_Path.empty(); attempt++)
    {
    char name[MAX_PATH + 1] = "";
    if (!GetTempFileNameA(base.c_str(), prefix, 0, name))
      {
      error = GetLastError();
      dir.clear();
      break;
      }
    files.push_back(name);

    dir = files.back() + "_d";
    if (CreateDirectoryA(dir.c_str(), nullptr))
      m_Path = dir;
    else if ((error = GetLastError()) != ERROR_ALREADY_EXISTS)
      break;
    }

  for (const std::string &file : files)
    DeleteFileA(file.c_str());

  if (m_Path.empty() && dir.empty())
    throw IRISException("Cannot generate temp filename for remote image in: %s (error %d)",
                        base.c_str(), (int) error);
  if (m_Path.empty())
    throw IRISException("Cannot create temp directory: %s (error %d)", dir.c_str(), (int) error);
#else
  std::string tmpl = base + "/" + prefix + "_XXXXXX";
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  char *dir = mkdtemp(buf.data());
  if (!dir)
    throw IRISException("Cannot create temp directory under: %s", base.c_str());
  m_Path = dir;
#endif
}

DownloadTempDir::~DownloadTempDir()
{
  if (!m_Keep)
    itksys::SystemTools::RemoveADirectory(m_Path);
}

RemoteDownload::RemoteDownload(std::string path, std::string temp_dir)
  : m_Path(std::move(path)), m_TempDir(std::move(temp_dir))
{}

RemoteDownload::~RemoteDownload()
{
  DeleteTemporaryFile();
}

RemoteDownload::RemoteDownload(RemoteDownload &&other) noexcept
  : m_Path(std::move(other.m_Path)), m_TempDir(std::move(other.m_TempDir))
{
  other.m_TempDir.clear();
}

RemoteDownload &RemoteDownload::operator=(RemoteDownload &&other) noexcept
{
  if (this != &other)
    {
    DeleteTemporaryFile();
    m_Path    = std::move(other.m_Path);
    m_TempDir = std::move(other.m_TempDir);
    other.m_TempDir.clear();
    }
  return *this;
}

void RemoteDownload::DeleteTemporaryFile()
{
  if (!m_TempDir.empty())
    itksys::SystemTools::RemoveADirectory(m_TempDir);
  m_TempDir.clear();
}


// -----------------------------------------------------------------------
//  RemoteImageSource
// -----------------------------------------------------------------------

void
RemoteImageSource::Upload(const std::string &, const std::string &url)
{
  throw IRISException("Files cannot be saved to this kind of URL: %s", url.c_str());
}

bool IsRemoteImageURL(const std::string &path)
{
  return path.find("://") != std::string::npos;
}

bool CanSaveToURL(const std::string &url)
{
#if SNAP_WITH_SSH
  if (url.substr(0, 6) == "scp://" || url.substr(0, 7) == "sftp://")
    return true;
#endif

#if SNAP_WITH_REMOTE_IO
  if (url.substr(0, 5) == "fw://")
    return true;
#endif

  return false;
}

std::string GetDefaultSaveURL(const std::string &url, const RemoteIOContext &ctx)
{
  if (!IsRemoteImageURL(url) || !CanSaveToURL(url))
    return url;

  try
    {
    SmartPtr<RemoteImageSource> src = CreateRemoteImageSource(url);
    if (ctx.connectionPool)
      src->SetConnectionPool(ctx.connectionPool);
    if (ctx.authDelegate)
      src->SetAuthDelegate(ctx.authDelegate);
    return src->GetSaveURL(url);
    }
  catch (std::exception &)
    {
    return url;
    }
}

std::string SiblingURL(const std::string &url, const std::string &filename)
{
  std::string url_path = url.substr(0, url.find_first_of("?#"));
  std::string suffix = url.substr(url_path.size());
  auto slash = url_path.rfind('/');
  if (slash == std::string::npos)
    throw IRISException("Cannot determine the directory of URL: %s", url.c_str());
  return url_path.substr(0, slash + 1) + UrlEncodePathSegment(filename) + suffix;
}

std::string ResolveITKSnapURL(const std::string &url)
{
  if (url.substr(0, 8) == "itksnap-")
    return url.substr(8);
  return url;
}

bool HasWorkspaceExtension(const std::string &path_or_url)
{
  std::string path = path_or_url;
  if (IsRemoteImageURL(path))
    path = path.substr(0, path.find_first_of("?#"));

  const std::string ext = ".itksnap";
  if (path.size() < ext.size())
    return false;
  for (std::size_t i = 0; i < ext.size(); i++)
    if (std::tolower((unsigned char) path[path.size() - ext.size() + i]) != ext[i])
      return false;
  return true;
}

std::string CollapseFullPathOrURL(const std::string &path_or_url)
{
  return IsRemoteImageURL(path_or_url)
           ? path_or_url
           : itksys::SystemTools::CollapseFullPath(path_or_url);
}

SCPURL ParseSCPURL(const std::string &url)
{
  // Expected form:  scp://[user@]host[:port]/path  or  sftp://...
  std::size_t scheme_len = 0;
  if (url.substr(0, 6) == "scp://")       scheme_len = 6;
  else if (url.substr(0, 7) == "sftp://") scheme_len = 7;
  else
    throw IRISException("SCPRemoteImageSource: URL must start with scp:// or sftp://: %s", url.c_str());

  std::string rest = url.substr(scheme_len);   // "[user@]host[:port]/path"

  auto slash = rest.find('/');
  if (slash == std::string::npos)
    throw IRISException("SCPRemoteImageSource: malformed URL (no path after host): %s", url.c_str());

  SCPURL parsed;
  std::string hostpart = rest.substr(0, slash);   // "user@host" or "host"
  parsed.path = UrlDecode(rest.substr(slash));    // "/absolute/path/to/file.ext"

  // Split optional user@ from host
  auto at = hostpart.rfind('@');
  if (at != std::string::npos)
    {
    parsed.username = UrlDecode(hostpart.substr(0, at));
    parsed.host     = hostpart.substr(at + 1);
    }
  else
    {
    parsed.host = hostpart;
    }

  // Split optional :port from host (e.g. "localhost:2222")
  auto colon = parsed.host.find(':');
  if (colon != std::string::npos)
    {
    std::string port_str = parsed.host.substr(colon + 1);
    char *end = nullptr;
    long port = std::strtol(port_str.c_str(), &end, 10);
    if (port_str.empty() || *end != '\0' || port < 1 || port > 65535)
      throw IRISException("SCPRemoteImageSource: invalid port in URL: %s", url.c_str());
    parsed.port = static_cast<int>(port);
    parsed.host = parsed.host.substr(0, colon);
    }

  if (parsed.host.empty())
    throw IRISException("SCPRemoteImageSource: malformed URL (no host): %s", url.c_str());

  return parsed;
}

std::string RemoteFilenameFromURL(const std::string &url)
{
  // Decode the last path component without the query string, e.g.
  // "scan%20T1.nii.gz?token=x" gives "scan T1.nii.gz". Taking the filename
  // again after decoding drops any directory that an encoded "/" (%2F) adds.
  std::string url_path = url.substr(0, url.find_first_of("?#"));
  std::string basename = itksys::SystemTools::GetFilenameName(
    UrlDecode(itksys::SystemTools::GetFilenameName(url_path)));
  if (basename.empty() || basename == "." || basename == "..")
    throw IRISException("Cannot determine the filename from URL: %s", url.c_str());
  return basename;
}

SmartPtr<RemoteSessionPool> CreateRemoteSessionPool()
{
#if SNAP_WITH_SSH
  return SSHConnectionPool::New().GetPointer();
#else
  return nullptr;
#endif
}

SmartPtr<RemoteImageSource> CreateRemoteImageSource(const std::string &url)
{
  if (url.substr(0, 6) == "scp://" || url.substr(0, 7) == "sftp://")
    {
#if SNAP_WITH_SSH
    return SCPRemoteImageSource::New().GetPointer();
#endif
    }
  else if (url.substr(0, 7) == "http://" || url.substr(0, 8) == "https://")
    {
#if SNAP_WITH_REMOTE_IO
    return HTTPRemoteImageSource::New().GetPointer();
#endif
    }
  else if (url.substr(0, 5) == "fw://")
    {
#if SNAP_WITH_REMOTE_IO
    return FlywheelRemoteImageSource::New().GetPointer();
#endif
    }
  else
    {
    throw IRISException("No remote image handler for URL: %s", url.c_str());
    }

  // We know the scheme, but its module is not in this build
  throw IRISException("This version of ITK-SNAP does not support %s:// URLs: %s",
                      url.substr(0, url.find("://")).c_str(), url.c_str());
}

RemoteDownload
DownloadRemoteFile(const std::string &url,
                   const RemoteIOContext &ctx,
                   const char *title)
{
  SmartPtr<RemoteImageSource> src = CreateRemoteImageSource(url);

  if (ctx.connectionPool)
    src->SetConnectionPool(ctx.connectionPool);
  if (ctx.authDelegate)
    src->SetAuthDelegate(ctx.authDelegate);

  RemoteFileCache file_cache;
  if (!ctx.appDataDir.empty() && ctx.remoteSettings)
    {
    file_cache.Initialize(ctx.appDataDir, ctx.remoteSettings);
    src->SetFileCache(&file_cache);
    }

  if (!title)
    title = SNAP_TRANSLATE_NOOP("ProgressTask", "Downloading %1");
  std::string filename = UrlDecode(
    itksys::SystemTools::GetFilenameName(url.substr(0, url.find_first_of("?#"))));

  ProgressTaskGuard guard(ctx.progressDelegate, title, true, filename);
  src->SetProgressCallback([&guard](std::size_t done, std::size_t total) {
    return guard.UpdateProgress(done, total);
  });

  std::string path = src->Download(url);
  return RemoteDownload(path, src->GetTemporaryDirectory());
}

void
SaveRemoteFile(const std::string &url,
               const RemoteIOContext &ctx,
               const std::function<void(const std::string &)> &write,
               const char *title)
{
  SmartPtr<RemoteImageSource> src = CreateRemoteImageSource(url);
  if (!src->CanUpload())
    throw IRISException("Files cannot be saved to this kind of URL: %s. "
                        "Please save to a local file, or to an scp://, sftp:// or fw:// URL.",
                        url.c_str());

  if (ctx.connectionPool)
    src->SetConnectionPool(ctx.connectionPool);
  if (ctx.authDelegate)
    src->SetAuthDelegate(ctx.authDelegate);

  // Write into a temp directory, under the URL's file name so that the
  // format is chosen from its extension. The directory is deleted on return.
  std::string filename = RemoteFilenameFromURL(url);
  DownloadTempDir tmpdir("itksnap_upload");
  std::string local_file = tmpdir.GetPath() + "/" + filename;
  write(local_file);

  // Every file that was written: the main one last, so that a reader of the
  // URL does not see it before the files it refers to
  std::vector<std::string> files;
  itksys::Directory dir;
  if (dir.Load(tmpdir.GetPath()))
    for (unsigned long i = 0; i < dir.GetNumberOfFiles(); i++)
      {
      std::string f = dir.GetFile(i);
      if (f != "." && f != ".." && f != filename &&
          !itksys::SystemTools::FileIsDirectory(tmpdir.GetPath() + "/" + f))
        files.push_back(f);
      }
  if (!itksys::SystemTools::FileExists(local_file, true))
    throw IRISException("No file was written for %s", url.c_str());
  files.push_back(filename);

  if (!title)
    title = SNAP_TRANSLATE_NOOP("ProgressTask", "Uploading %1");

  // The URL's cache entry is stale from the moment the upload starts
  if (!ctx.appDataDir.empty() && ctx.remoteSettings)
    {
    RemoteFileCache file_cache;
    file_cache.Initialize(ctx.appDataDir, ctx.remoteSettings);
    file_cache.Invalidate(url);
    }

  for (const std::string &f : files)
    {
    ProgressTaskGuard guard(ctx.progressDelegate, title, true, f);
    src->SetProgressCallback([&guard](std::size_t done, std::size_t total) {
      return guard.UpdateProgress(done, total);
    });
    src->Upload(tmpdir.GetPath() + "/" + f, f == filename ? url : SiblingURL(url, f));
    }
}
