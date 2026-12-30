#include "SCPRemoteImageSource.h"
#include "IRISException.h"
#include "RemoteFileCache.h"
#include "SSHConnectionPool.h"
#include <itksys/SystemTools.hxx>
#include <libssh/sftp.h>
#include <algorithm>
#include <fcntl.h>
#include <fstream>
#include <vector>

namespace {

/** RAII wrapper: closes an sftp_file on scope exit. */
struct SFTPFileGuard {
  sftp_file f;
  ~SFTPFileGuard() { sftp_close(f); }
};

/**
 * The pool that was given to the source, or if there is none, a new one that
 * is stored in tmp_pool and closes its session when tmp_pool goes out of scope.
 */
SSHConnectionPool *
GetSSHConnectionPool(RemoteSessionPool *pool, SmartPtr<SSHConnectionPool> &tmp_pool)
{
  if (auto *ssh_pool = dynamic_cast<SSHConnectionPool *>(pool))
    return ssh_pool;
  tmp_pool = SSHConnectionPool::New();
  return tmp_pool;
}

} // anonymous namespace

std::string
SCPRemoteImageSource::Download(const std::string &url)
{
  m_TemporaryDirectory.clear();

  SCPURL parsed = ParseSCPURL(url);
  const std::string &host = parsed.host, &username = parsed.username, &remotepath = parsed.path;
  int port = parsed.port;

  // Preserve the original basename so ITK extension detection works.
  std::string basename = itksys::SystemTools::GetFilenameName(remotepath);
  if (basename.empty() || basename == "." || basename == "..")
    throw IRISException("SCPRemoteImageSource: URL path ends in a directory, not a file: %s", url.c_str());

  // Acquire an authenticated SSH + SFTP session via the connection pool.
  // When no external pool was provided (single-file download) we create a
  // temporary one that lives for the duration of this call; its destructor
  // calls CloseAll(), disconnecting and freeing the session automatically.
  // Any passwords/passphrases are requested through m_AuthDelegate between
  // connection attempts; failures throw with the specific SSH error.
  SmartPtr<SSHConnectionPool> tmp_pool;
  SSHConnectionPool *pool = GetSSHConnectionPool(m_ConnectionPool, tmp_pool);

  SSHConnectionPool::SessionPair pair = pool->GetOrCreate(host, username, m_AuthDelegate, port);

  ssh_session  session = pair.ssh;
  sftp_session sftp    = pair.sftp;

  // Query remote file attributes: size for progress display, mtime for cache validation.
  std::size_t file_size   = 0;
  uint64_t    attr_size   = 0;
  uint32_t    attr_mtime  = 0;
  if (sftp_attributes attrs = sftp_stat(sftp, remotepath.c_str()))
    {
    attr_size  = attrs->size;
    attr_mtime = attrs->mtime;
    file_size  = static_cast<std::size_t>(attr_size);
    sftp_attributes_free(attrs);
    }

  // Cache lookup: if we have a valid cached copy, return it immediately.
  if (m_FileCache)
    {
    std::string cached = m_FileCache->Lookup(url, attr_size, attr_mtime);
    if (!cached.empty())
      {
      ReportProgress(file_size, file_size);
      return cached;
      }
    }

  // Open the remote file for reading
  sftp_file remote_file = sftp_open(sftp, remotepath.c_str(), O_RDONLY, 0);
  if (!remote_file)
    throw IRISException("SCPRemoteImageSource: Cannot open remote file '%s': %s",
                        remotepath.c_str(), ssh_get_error(session));

  SFTPFileGuard file_guard{remote_file};

  // Create local temp directory and destination path. The directory, with any
  // partial file, is removed if the download fails or is cancelled.
  DownloadTempDir tmpdir("itksnap_remote");
  std::string dest = tmpdir.GetPath() + "/" + basename;

  std::ofstream outfile(dest, std::ios::binary);
  if (!outfile)
    throw IRISException("SCPRemoteImageSource: Cannot create local file '%s'", dest.c_str());

  // Stream remote file to disk in chunks, reporting progress each iteration
  constexpr std::size_t chunk = 65536;
  std::vector<char>     buf(chunk);
  std::size_t           bytes_read = 0;

  ReportProgress(0, file_size);

  while (true)
  {
    ssize_t n = sftp_read(remote_file, buf.data(), chunk);
    if (n == 0)
      break;
    if (n < 0)
      throw IRISException("SCPRemoteImageSource: SFTP read error on '%s': %s",
                          remotepath.c_str(), ssh_get_error(session));
    outfile.write(buf.data(), n);
    if (!outfile)
      throw IRISException("SCPRemoteImageSource: Write error to '%s'", dest.c_str());
    bytes_read += static_cast<std::size_t>(n);
    ReportProgress(bytes_read, file_size);
  }

  // If file size was unknown the loop never posted a 100% signal; do it now
  // so the callback can finalise its display unconditionally.
  if (file_size == 0)
    ReportProgress(bytes_read, bytes_read);

  outfile.close();
  if (!outfile)
    throw IRISException("SCPRemoteImageSource: Write error to '%s'", dest.c_str());

  // Store in cache (moves the file to the cache dir; returns final path to use).
  std::string path = m_FileCache ? m_FileCache->Store(url, dest, attr_size, attr_mtime) : dest;
  if (path == dest)
    m_TemporaryDirectory = tmpdir.Keep();
  return path;
}

void
SCPRemoteImageSource::Upload(const std::string &local_path, const std::string &url)
{
  SCPURL parsed = ParseSCPURL(url);
  const std::string &remotepath = parsed.path;

  std::string basename = itksys::SystemTools::GetFilenameName(remotepath);
  if (basename.empty() || basename == "." || basename == "..")
    throw IRISException("SCPRemoteImageSource: URL path ends in a directory, not a file: %s", url.c_str());

  std::ifstream infile(local_path, std::ios::binary | std::ios::ate);
  if (!infile)
    throw IRISException("SCPRemoteImageSource: Cannot read local file '%s'", local_path.c_str());
  std::size_t file_size = static_cast<std::size_t>(infile.tellg());
  infile.seekg(0);

  // The session comes from the pool, as in Download()
  SmartPtr<SSHConnectionPool> tmp_pool;
  SSHConnectionPool *pool = GetSSHConnectionPool(m_ConnectionPool, tmp_pool);
  SSHConnectionPool::SessionPair pair =
    pool->GetOrCreate(parsed.host, parsed.username, m_AuthDelegate, parsed.port);
  ssh_session  session = pair.ssh;
  sftp_session sftp    = pair.sftp;

  // Write to a temporary name next to the target. It is removed if anything
  // fails before the file has been renamed over the target.
  std::string remote_dir = itksys::SystemTools::GetFilenamePath(remotepath);
  std::string temp_path = remote_dir + "/." + basename + ".itksnap-upload";
  struct TempFileGuard
  {
    sftp_session sftp;
    std::string  path;
    bool         keep = false;
    ~TempFileGuard() { if (!keep) sftp_unlink(sftp, path.c_str()); }
  };

  sftp_file remote_file =
    sftp_open(sftp, temp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (!remote_file)
    throw IRISException("SCPRemoteImageSource: Cannot create remote file '%s': %s",
                        temp_path.c_str(), ssh_get_error(session));
  TempFileGuard temp_guard{ sftp, temp_path };

  {
  SFTPFileGuard file_guard{remote_file};

  constexpr std::size_t chunk = 65536;
  std::vector<char>     buf(chunk);
  std::size_t           bytes_sent = 0;
  ReportProgress(0, file_size);
  while (bytes_sent < file_size)
    {
    std::size_t n = std::min(chunk, file_size - bytes_sent);
    if (!infile.read(buf.data(), n))
      throw IRISException("SCPRemoteImageSource: Read error on '%s'", local_path.c_str());

    // sftp_write may write less than asked, up to the server's limit
    for (std::size_t done = 0; done < n;)
      {
      ssize_t w = sftp_write(remote_file, buf.data() + done, n - done);
      if (w <= 0)
        throw IRISException("SCPRemoteImageSource: SFTP write error on '%s': %s",
                            temp_path.c_str(), ssh_get_error(session));
      done += static_cast<std::size_t>(w);
      }
    bytes_sent += n;
    ReportProgress(bytes_sent, file_size);
    }
  if (file_size == 0)
    ReportProgress(0, 0);
  }

  // Rename over the target. SFTP version 3, which OpenSSH uses, cannot rename
  // onto an existing file, so remove the target first if the rename fails.
  if (sftp_rename(sftp, temp_path.c_str(), remotepath.c_str()) == 0)
    {
    temp_guard.keep = true;
    return;
    }

  sftp_attributes target = sftp_stat(sftp, remotepath.c_str());
  if (!target)
    throw IRISException("SCPRemoteImageSource: Cannot rename '%s' to '%s': %s",
                        temp_path.c_str(), remotepath.c_str(), ssh_get_error(session));
  sftp_attributes_free(target);

  if (sftp_unlink(sftp, remotepath.c_str()) != 0)
    throw IRISException("SCPRemoteImageSource: Cannot replace remote file '%s': %s",
                        remotepath.c_str(), ssh_get_error(session));

  // The old file is gone now, so keep the uploaded copy whatever happens
  temp_guard.keep = true;
  if (sftp_rename(sftp, temp_path.c_str(), remotepath.c_str()) != 0)
    throw IRISException("SCPRemoteImageSource: Cannot rename '%s' to '%s': %s. "
                        "The uploaded file has been kept as '%s'.",
                        temp_path.c_str(), remotepath.c_str(), ssh_get_error(session),
                        temp_path.c_str());
}
