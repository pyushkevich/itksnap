#include "HTTPRemoteImageSource.h"
#include "IRISException.h"
#include "RemoteFileCache.h"
#include "RESTClient.h"
#include <cstdio>
#include <memory>

std::string
HTTPRemoteImageSource::Download(const std::string &url)
{
  m_TemporaryDirectory.clear();

  // The local filename keeps the extension, so that ITK can detect the format
  std::string basename = RemoteFilenameFromURL(url);

  // Cache lookup: if we have a cached copy with validation tokens, we can do
  // a conditional GET to avoid a full re-download.
  RemoteFileCache::HTTPCacheEntry cached;
  if (m_FileCache)
    cached = m_FileCache->LookupHTTP(url);

  // The temp directory, with any partial file, is removed if the download
  // fails or is cancelled. The file is closed first.
  DownloadTempDir tmpdir("itksnap_remote");
  std::string dest = tmpdir.GetPath() + "/" + basename;

  std::unique_ptr<FILE, int (*)(FILE *)> outfile(fopen(dest.c_str(), "wb"), fclose);
  if (!outfile)
    throw IRISException("HTTPRemoteImageSource: cannot create local file '%s'", dest.c_str());

  RESTClient<> client;
  client.SetOutputFile(outfile.get());
  client.SetStallTimeout(DOWNLOAD_STALL_TIMEOUT_SEC);

  // Follow redirects (moved files, share links). The cache entry is still
  // keyed by the original URL.
  client.SetFollowRedirects(true);

  if (m_ProgressCallback)
    {
    client.SetProgressCallback(
      &m_ProgressCallback,
      [](void *data, size_t done, size_t total) -> bool
      {
        auto *cb = static_cast<DownloadProgressCallback *>(data);
        return (*cb)(done, total);
      });
    }

  // If we have cached tokens, attempt a conditional GET.
  if (!cached.local_path.empty())
    {
    if (!cached.etag.empty())
      client.SetRequestHeader("If-None-Match", cached.etag.c_str());
    if (!cached.last_modified.empty())
      client.SetRequestHeader("If-Modified-Since", cached.last_modified.c_str());
    }

  client.Get("%s", url.c_str());
  if (fclose(outfile.release()) != 0)
    throw IRISException("HTTPRemoteImageSource: write error to '%s'", dest.c_str());

  long code = client.GetHTTPCode();

  // Cached copy is still valid — the empty temp file is discarded.
  if (code == 304)
    return cached.local_path;

  if (code != 200)
    throw IRISException("HTTPRemoteImageSource: HTTP %ld downloading %s", code, url.c_str());

  // Store the downloaded file in cache along with any HTTP validation tokens.
  std::string path = m_FileCache
    ? m_FileCache->StoreHTTP(url, dest,
                             client.GetResponseHeader("etag"),
                             client.GetResponseHeader("last-modified"))
    : dest;
  if (path == dest)
    m_TemporaryDirectory = tmpdir.Keep();
  return path;
}
