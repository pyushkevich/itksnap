#include "RESTClient.h"
#include <sstream>
#include <fstream>
#include <cstdarg>
#include <algorithm>
#include <cctype>
#include <vector>
#include <chrono>
#include <thread>
#include "IRISException.h"
#include "itksys/SystemTools.hxx"
#include "itksys/MD5.h"
#include "FormattedTable.h"

using itksys::SystemTools;

#ifdef WIN32
#  define CURL_STATICLIB
#endif
#include <curl/curl.h>

namespace RESTClient_internal
{

template <typename ServerTraits>
int
progress_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
  // Sometimes this is called with zeros, which is fine, we should still let the GUI know
  // so it refreshes at least.
  auto *cbi = static_cast<typename RESTClient<ServerTraits>::ProgressCallbackInfo *>(clientp);
  cbi->total = dltotal + ultotal;
  cbi->done = dlnow + ulnow;

  // A non-zero return value makes CURL abort with CURLE_ABORTED_BY_CALLBACK
  return cbi->fn(cbi->data, cbi->done, cbi->total) ? 0 : 1;
}

// Expand a printf-style pattern into a string of whatever length is needed.
// The va_list is copied, so the caller's args can still be used afterwards.
std::string
format_va(const char *pattern, std::va_list args)
{
  std::va_list args_size;
  va_copy(args_size, args);
  int n = vsnprintf(nullptr, 0, pattern, args_size);
  va_end(args_size);
  if (n < 0)
    throw IRISException("Error formatting REST request '%s'", pattern);

  std::vector<char> buffer(n + 1);
  std::va_list args_fill;
  va_copy(args_fill, args);
  vsnprintf(buffer.data(), buffer.size(), pattern, args_fill);
  va_end(args_fill);
  return std::string(buffer.data(), n);
}

void mutex_lock(CURL *handle, curl_lock_data data, curl_lock_access access, void *clientp)
{
  std::mutex* m = static_cast<std::mutex*>(clientp);
  m->lock();
}

void mutex_unlock(CURL *handle, curl_lock_data data, curl_lock_access access, void *clientp)
{
  std::mutex* m = static_cast<std::mutex*>(clientp);
  m->unlock();
}


// Frees a request's header list and form data when the request is done,
// also when it throws. The options are cleared first, since the curl handle
// is reused and must not keep pointers to the freed lists.
struct CurlRequestLists
{
  CURL *curl;
  curl_slist *headers = nullptr;
  curl_httppost *form = nullptr;

  CurlRequestLists(CURL *c) : curl(c) {}
  ~CurlRequestLists()
  {
    if (headers)
      {
      curl_easy_setopt(curl, CURLOPT_HTTPHEADER, nullptr);
      curl_slist_free_all(headers);
      }
    if (form)
      {
      curl_easy_setopt(curl, CURLOPT_HTTPPOST, nullptr);
      curl_formfree(form);
      }
  }
};

} // namespace RESTClient_internal

using namespace std;

template <class ServerTraits>
RESTSharedData<ServerTraits>::RESTSharedData()
{
  m_CurlShare = curl_share_init();

  if constexpr(ServerTraits::IncludeCookiesInCurlShare)
    curl_share_setopt(m_CurlShare, CURLSHOPT_SHARE, CURL_LOCK_DATA_COOKIE);

  if constexpr(ServerTraits::IncludeSSLSessionInCurlShare)
    curl_share_setopt(m_CurlShare, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);

  curl_share_setopt(m_CurlShare, CURLSHOPT_LOCKFUNC, RESTClient_internal::mutex_lock);
  curl_share_setopt(m_CurlShare, CURLSHOPT_UNLOCKFUNC, RESTClient_internal::mutex_unlock);
  curl_share_setopt(m_CurlShare, CURLSHOPT_USERDATA, &m_Mutex);
}

template <class ServerTraits>
RESTSharedData<ServerTraits>::~RESTSharedData()
{
  curl_share_setopt(m_CurlShare, CURLSHOPT_LOCKFUNC, nullptr);
  curl_share_setopt(m_CurlShare, CURLSHOPT_UNLOCKFUNC, nullptr);
  curl_share_cleanup(m_CurlShare);
}


template <typename ServerTraits>
RESTClient<ServerTraits>::RESTClient(SharedData *sd)
{
  // Initialize the multi-handle
  m_CurlMulti = curl_multi_init();

  // Initialize CURL
  m_Curl = curl_easy_init();

  // Sharing business
  if(sd)
  {
    m_SharedData = sd;
    curl_easy_setopt(m_Curl, CURLOPT_SHARE, m_SharedData);
  }

  // Error buffer
  m_ErrorBuffer = new char[CURL_ERROR_SIZE];
  m_ErrorBuffer[0] = 0;
  curl_easy_setopt(m_Curl, CURLOPT_ERRORBUFFER, m_ErrorBuffer);

  // Bound the TCP handshake so background threads that hold m_Mutex never block
  // the main thread indefinitely when a server is unreachable.
  curl_easy_setopt(m_Curl, CURLOPT_CONNECTTIMEOUT, 10L);

  m_UploadMessageBuffer[0] = 0;
  m_MessageBuffer[0] = 0;
  m_OutputFile = NULL;
  m_ReceiveCookieMode = false;

}

template <typename ServerTraits>
RESTClient<ServerTraits>::~RESTClient()
{
  curl_easy_cleanup(m_Curl);
  curl_multi_cleanup(m_CurlMulti);
  delete[] m_ErrorBuffer;
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetVerbose(bool verbose)
{
  curl_easy_setopt(m_Curl, CURLOPT_VERBOSE, (long)verbose);
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetFollowRedirects(bool follow)
{
  m_FollowRedirects = follow;
  curl_easy_setopt(m_Curl, CURLOPT_FOLLOWLOCATION, follow ? 1L : 0L);

  // Guard against redirect loops (older CURL versions follow without limit)
  curl_easy_setopt(m_Curl, CURLOPT_MAXREDIRS, 10L);
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetOutputFile(FILE *outfile)
{
  m_OutputFile = outfile;
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetupCookies(bool receive_cookie_mode)
{
  m_Traits.SetupCookies(m_SharedData ? m_SharedData->GetShare() : nullptr,
                        m_Curl,
                        GetServerURL().c_str(),
                        receive_cookie_mode);
}

template <class ServerTraits>
void
RESTClient<ServerTraits>::CurlMultiPerform()
{
  // Add the CURL easy handle to the multi-handle
  curl_multi_add_handle(m_CurlMulti, m_Curl);

  int still_running;

  // Start each transfer with no progress
  m_CallbackInfo.done = m_CallbackInfo.total = 0;

  // Keep track of the last time we called the callback
  auto callback_time = std::chrono::steady_clock::now();
  do
  {
    CURLMcode mc = curl_multi_perform(m_CurlMulti, &still_running);

    if (!mc && still_running)
    {
      /* wait for activity, timeout or "nothing" */
#if LIBCURL_VERSION_NUM >= 0x074200
      mc = curl_multi_poll(m_CurlMulti, NULL, 0, 50, NULL);
#else
      // curl_multi_poll is new in curl 7.66 (Rocky/RHEL 8 has 7.61). curl_multi_wait
      // returns at once when there is nothing to wait on, so sleep instead.
      int numfds = 0;
      mc = curl_multi_wait(m_CurlMulti, NULL, 0, 50, &numfds);
      if (!mc && numfds == 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
    }

    if (mc)
    {
      curl_multi_remove_handle(m_CurlMulti, m_Curl);
      throw IRISException("CURL library error: %s\n%s", curl_multi_strerror(mc), m_ErrorBuffer);
    }

    // Make a callback at this time interval for smooth behavior, even when CURL
    // reports nothing (e.g., while the server computes a response). Repeat the
    // last progress CURL reported, so that the progress shown does not jump.
    // Not once the transfer has ended: it may have been cancelled by the callback.
    auto now = std::chrono::steady_clock::now();
    if (still_running && m_CallbackInfo.fn &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - callback_time).count() >= 50)
    {
      callback_time = now;
      if (!m_CallbackInfo.fn(m_CallbackInfo.data, m_CallbackInfo.done, m_CallbackInfo.total))
      {
        curl_multi_remove_handle(m_CurlMulti, m_Curl);
        throw IRISUserCancelException("Transfer cancelled by user");
      }
    }

  } while (still_running); /* if there are still transfers, loop */

  // Read the messages from the CURL handle that completed
  CURLcode result = CURLE_OK;
  struct CURLMsg *m;
  do
  {
    int msgq = 0;
    m = curl_multi_info_read(m_CurlMulti, &msgq);
    if (m && (m->msg == CURLMSG_DONE))
      result = m->data.result;
  } while (m);

  // Detach the handle before throwing, so that the client can be used again
  curl_multi_remove_handle(m_CurlMulti, m_Curl);

  if (result == CURLE_ABORTED_BY_CALLBACK)
    throw IRISUserCancelException("Transfer cancelled by user");
  else if (result != CURLE_OK)
    throw IRISException("CURL library error: %s\n%s", curl_easy_strerror(result), m_ErrorBuffer);
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetServerURL(const char *baseurl)
{
  m_Traits.SetServerURL(baseurl);
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetReceiveCookieMode(bool mode)
{
  m_ReceiveCookieMode = true;
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::Get(const char *rel_url, ...)
{
  bool         rc;
  std::va_list args;
  va_start(args, rel_url);

  try
  {
    rc = this->GetVA(rel_url, args);
  }
  catch (IRISException &exc)
  {
    va_end(args);
    throw;
  }

  va_end(args);
  return rc;
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::GetVA(const char *rel_url, std::va_list args)
{
  // Expand the URL. It is passed on to Post as an argument, not as a
  // pattern, so that '%' characters in the expanded URL are left alone
  std::string url = RESTClient_internal::format_va(rel_url, args);

  // Use the same code as POST, but with null string
  return this->Post("%s", NULL, url.c_str());
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::Delete(const char *rel_url, ...)
{
  std::va_list args;
  va_start(args, rel_url);
  std::string url = RESTClient_internal::format_va(rel_url, args);
  va_end(args);

  // A DELETE is sent like a GET, with the method name changed. The method is
  // set back afterwards, since the curl handle may be used again
  curl_easy_setopt(m_Curl, CURLOPT_CUSTOMREQUEST, "DELETE");
  bool rc;
  try
  {
    rc = this->Post("%s", NULL, url.c_str());
  }
  catch (IRISException &exc)
  {
    curl_easy_setopt(m_Curl, CURLOPT_CUSTOMREQUEST, nullptr);
    throw;
  }
  curl_easy_setopt(m_Curl, CURLOPT_CUSTOMREQUEST, nullptr);
  return rc;
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::Post(const char *rel_url, const char *post_string, ...)
{
  bool         rc;
  std::va_list args;
  va_start(args, post_string);

  try
  {
    rc = this->PostVA(rel_url, post_string, args);
  }
  catch (IRISException &exc)
  {
    va_end(args);
    throw;
  }

  va_end(args);
  return rc;
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::PostVA(const char *rel_url, const char *post_string, std::va_list args)
{
  // Calling vsnprintf multiple times with the same args fails on Windows. Instead we
  // can concatenate the URL string and the post string, call vasnprintf once, and then
  // split the buffers. We just need a separator that would not be expected.
  const char *sep = "@@@SEP@@@";
  std::string joint_pattern = post_string
                                ? std::string(rel_url) + std::string(sep) + std::string(post_string)
                                : std::string(rel_url);

  // Expand the URL
  std::string url_buffer = RESTClient_internal::format_va(joint_pattern.c_str(), args);

  // Split into url and post sections
  std::string url_filled, post_filled;
  if (post_string)
  {
    std::string ub(url_buffer);
    size_t      pos = ub.find(sep);
    url_filled = ub.substr(0, pos);
    post_filled = ub.substr(pos + strlen(sep));
  }
  else
    url_filled = std::string(url_buffer);

  // The URL to post to
  string url = this->MakeFullURL(url_filled);
  curl_easy_setopt(m_Curl, CURLOPT_URL, url.c_str());

  // The cookie JAR
  SetupCookies(m_ReceiveCookieMode);

  // The POST data
  if (post_string)
    curl_easy_setopt(m_Curl, CURLOPT_POSTFIELDS, post_filled.c_str());

  // Capture output
  m_Output.clear();

  // If there is no output file, use the default callback
  if (!m_OutputFile)
  {
    curl_easy_setopt(m_Curl, CURLOPT_WRITEFUNCTION, RESTClient::WriteCallback);
    curl_easy_setopt(m_Curl, CURLOPT_WRITEDATA, &m_Output);
  }
  else
  {
    curl_easy_setopt(m_Curl, CURLOPT_WRITEFUNCTION, RESTClient::WriteToFileCallback);
    curl_easy_setopt(m_Curl, CURLOPT_WRITEDATA, m_OutputFile);
  }

  // Set the callback function for progress
  if (m_CallbackInfo.fn)
  {
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFOFUNCTION, RESTClient_internal::progress_callback<ServerTraits>);
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFODATA, &m_CallbackInfo);
    curl_easy_setopt(m_Curl, CURLOPT_NOPROGRESS, 0);
  }

  // Capture response headers
  m_ResponseHeaders.clear();
  curl_easy_setopt(m_Curl, CURLOPT_HEADERFUNCTION, RESTClient::HeaderCallback);
  curl_easy_setopt(m_Curl, CURLOPT_HEADERDATA, &m_ResponseHeaders);

  // Apply any extra request headers (e.g. If-None-Match for conditional GET).
  // The list is freed when this function returns or throws
  RESTClient_internal::CurlRequestLists lists(m_Curl);
  for (auto &kv : m_ExtraRequestHeaders)
    {
    std::string h = kv.first + ": " + kv.second;
    lists.headers = curl_slist_append(lists.headers, h.c_str());
    }
  if (lists.headers)
    curl_easy_setopt(m_Curl, CURLOPT_HTTPHEADER, lists.headers);

  // Perform the operation - this will throw exception on error
  CurlMultiPerform();

  // Capture the response code
  m_HTTPCode = 0L;
  curl_easy_getinfo(m_Curl, CURLINFO_RESPONSE_CODE, &m_HTTPCode);

  // Get the code
  return m_HTTPCode == 200L;
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetProgressCallback(void *cb_data, ProgressCallbackFunction fn)
{
  m_CallbackInfo = ProgressCallbackInfo();
  m_CallbackInfo.data = cb_data;
  m_CallbackInfo.fn = fn;
}

template <class ServerTraits>
void
RESTClient<ServerTraits>::RemoveProgressCallback()
{
  m_CallbackInfo = ProgressCallbackInfo();
}

template <class ServerTraits>
void
RESTClient<ServerTraits>::SetStallTimeout(long seconds)
{
  // Abort when fewer than 1 byte per second are transferred for this long
  curl_easy_setopt(m_Curl, CURLOPT_LOW_SPEED_LIMIT, seconds > 0 ? 1L : 0L);
  curl_easy_setopt(m_Curl, CURLOPT_LOW_SPEED_TIME, seconds > 0 ? seconds : 0L);
}

template <class ServerTraits>
bool
RESTClient<ServerTraits>::PostMultipart(const char *rel_url, RESTMultipartData *data, ...)
{
  // Expand the URL
  std::va_list args;
  va_start(args, data);
  std::string url_buffer = RESTClient_internal::format_va(rel_url, args);
  va_end(args);

  // The URL to post to
  string url = this->MakeFullURL(url_buffer);
  curl_easy_setopt(m_Curl, CURLOPT_URL, url.c_str());

  // The cookie JAR
  SetupCookies(m_ReceiveCookieMode);

  // Use the new mime interface. The mime structure is freed when this
  // function returns or throws
  struct MimeGuard
  {
    CURL *curl;
    curl_mime *mime;
    ~MimeGuard()
    {
      curl_easy_setopt(curl, CURLOPT_MIMEPOST, nullptr);
      curl_mime_free(mime);
    }
  } mime_guard{ m_Curl, curl_mime_init(m_Curl) };
  curl_mime *mime = mime_guard.mime;

  // Add the file
  for(auto &mp : data->m_Parts)
  {
    auto *part = curl_mime_addpart(mime);
    curl_mime_name(part, mp.first.c_str());
    curl_mime_type(part, mp.second.mime_type.c_str());
    if(mp.second.file_path.size())
    {
      // Streamed from the file; this also sets the part's file name, which
      // the explicit file name below replaces
      if(curl_mime_filedata(part, mp.second.file_path.c_str()) != CURLE_OK)
        throw IRISException("Cannot read file %s for upload", mp.second.file_path.c_str());
    }
    else if(mp.second.byte_array_size > 0)
    {
      curl_mime_data(part, mp.second.byte_array, mp.second.byte_array_size);
    }
    else
    {
      curl_mime_data(part, mp.second.value.c_str(), CURL_ZERO_TERMINATED);
    }
    if(mp.second.filename.size())
      curl_mime_filename(part, mp.second.filename.c_str());
  }

  // Set the mime request
  curl_easy_setopt(m_Curl, CURLOPT_MIMEPOST, mime);

  // Apply any extra request headers (e.g. Authorization). The list is freed
  // when this function returns or throws
  RESTClient_internal::CurlRequestLists lists(m_Curl);
  for (auto &kv : m_ExtraRequestHeaders)
    {
    std::string h = kv.first + ": " + kv.second;
    lists.headers = curl_slist_append(lists.headers, h.c_str());
    }
  if (lists.headers)
    curl_easy_setopt(m_Curl, CURLOPT_HTTPHEADER, lists.headers);

  // Capture output
  m_Output.clear();
  curl_easy_setopt(m_Curl, CURLOPT_WRITEFUNCTION, RESTClient::WriteCallback);
  curl_easy_setopt(m_Curl, CURLOPT_WRITEDATA, &m_Output);

  // Set the callback functions
  if (m_CallbackInfo.fn)
  {
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFOFUNCTION, RESTClient_internal::progress_callback<ServerTraits>);
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFODATA, &m_CallbackInfo);
    curl_easy_setopt(m_Curl, CURLOPT_NOPROGRESS, 0);
  }

  // Make request
  /*
  CURLcode res = curl_easy_perform(m_Curl);

  if (res != CURLE_OK)
    throw IRISException("CURL library error: %s\n%s", curl_easy_strerror(res), m_ErrorBuffer);
  */
  CurlMultiPerform();

  // Get the upload statistics
  double upload_size, upload_time;
  curl_easy_getinfo(m_Curl, CURLINFO_SIZE_UPLOAD, &upload_size);
  curl_easy_getinfo(m_Curl, CURLINFO_TOTAL_TIME, &upload_time);
  snprintf(m_UploadMessageBuffer,
           sizeof(m_UploadMessageBuffer),
           "%.1f Mb in %.1f s",
           upload_size / 1.0e6,
           upload_time);

  // Capture the response code
  m_HTTPCode = 0L;
  curl_easy_getinfo(m_Curl, CURLINFO_RESPONSE_CODE, &m_HTTPCode);

  // Get the code
  return m_HTTPCode == 200L;
}

template <typename ServerTraits>
bool
RESTClient<ServerTraits>::UploadFile(const char              *rel_url,
                                     const char              *filename,
                                     std::map<string, string> extra_fields,
                                     ...)
{
  // Expand the URL
  std::va_list args;
  va_start(args, extra_fields);
  std::string url_buffer = RESTClient_internal::format_va(rel_url, args);

  // The URL to post to
  string url = this->MakeFullURL(url_buffer);
  curl_easy_setopt(m_Curl, CURLOPT_URL, url.c_str());

  // The cookie JAR
  SetupCookies(m_ReceiveCookieMode);

  // Get the full path and just the name from the filename
  string fn_full_path = SystemTools::CollapseFullPath(filename);
  string fn_name = SystemTools::GetFilenameName(filename);

  // Use the multi-part (-F) commands. The form and header list are freed
  // when this function returns or throws
  RESTClient_internal::CurlRequestLists lists(m_Curl);
  struct curl_httppost *&formpost = lists.form;
  struct curl_httppost *lastptr = NULL;
  struct curl_slist    *&headerlist = lists.headers;
  static const char     buf[] = "Expect:";

  /* Fill in the file upload field */
  curl_formadd(
    &formpost, &lastptr, CURLFORM_COPYNAME, "myfile", CURLFORM_FILE, fn_full_path.c_str(), CURLFORM_END);

  /* Fill in the filename field */
  curl_formadd(
    &formpost, &lastptr, CURLFORM_COPYNAME, "filename", CURLFORM_COPYCONTENTS, fn_name.c_str(), CURLFORM_END);

  /* Fill in the submit field too, even if this is rarely needed */
  curl_formadd(
    &formpost, &lastptr, CURLFORM_COPYNAME, "submit", CURLFORM_COPYCONTENTS, "send", CURLFORM_END);

  /* Add the extra form fields */
  for (std::map<string, string>::const_iterator it = extra_fields.begin(); it != extra_fields.end();
       ++it)
  {
    char post_buffer[4096];
    vsnprintf(post_buffer, 4096, it->second.c_str(), args);

    curl_formadd(&formpost,
                 &lastptr,
                 CURLFORM_COPYNAME,
                 it->first.c_str(),
                 CURLFORM_COPYCONTENTS,
                 post_buffer,
                 CURLFORM_END);
  }

  // Done expanding args
  va_end(args);

  /* initialize custom header list (stating that Expect: 100-continue is not wanted */
  headerlist = curl_slist_append(headerlist, buf);

  curl_easy_setopt(m_Curl, CURLOPT_HTTPHEADER, headerlist);
  curl_easy_setopt(m_Curl, CURLOPT_HTTPPOST, formpost);

  // Capture output
  m_Output.clear();
  curl_easy_setopt(m_Curl, CURLOPT_WRITEFUNCTION, RESTClient::WriteCallback);
  curl_easy_setopt(m_Curl, CURLOPT_WRITEDATA, &m_Output);

  // Set the callback functions
  if (m_CallbackInfo.fn)
  {
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFOFUNCTION, RESTClient_internal::progress_callback<ServerTraits>);
    curl_easy_setopt(m_Curl, CURLOPT_XFERINFODATA, &m_CallbackInfo);
    curl_easy_setopt(m_Curl, CURLOPT_NOPROGRESS, 0);
  }

  // Make request
  /*
  CURLcode res = curl_easy_perform(m_Curl);

  if (res != CURLE_OK)
    throw IRISException("CURL library error: %s\n%s", curl_easy_strerror(res), m_ErrorBuffer);
  */
  CurlMultiPerform();

  // Get the upload statistics
  double upload_size, upload_time;
  curl_easy_getinfo(m_Curl, CURLINFO_SIZE_UPLOAD, &upload_size);
  curl_easy_getinfo(m_Curl, CURLINFO_TOTAL_TIME, &upload_time);
  snprintf(m_UploadMessageBuffer,
           sizeof(m_UploadMessageBuffer),
           "%.1f Mb in %.1f s",
           upload_size / 1.0e6,
           upload_time);


  // Capture the response code
  m_HTTPCode = 0L;
  curl_easy_getinfo(m_Curl, CURLINFO_RESPONSE_CODE, &m_HTTPCode);

  // Get the code
  return m_HTTPCode == 200L;
}

template <typename ServerTraits>
const char *
RESTClient<ServerTraits>::GetOutput()
{
  return m_Output.c_str();
}

template <class ServerTraits>
const char *
RESTClient<ServerTraits>::GetErrorString() const
{
  if(strlen(m_ErrorBuffer))
    return m_ErrorBuffer;
  else if(m_HTTPCode != 200L && m_Output.size())
    return m_Output.c_str();
  else return "";
}

template <class ServerTraits>
long
RESTClient<ServerTraits>::GetHTTPCode() const
{
  return m_HTTPCode;
}

template <typename ServerTraits>
std::string
RESTClient<ServerTraits>::GetFormattedCSVOutput(bool header)
{
  FormattedTable ft;
  ft.ParseCSV(m_Output);
  ostringstream oss;
  ft.Print(oss);
  return oss.str();
}

template <typename ServerTraits>
const char *
RESTClient<ServerTraits>::GetResponseText()
{
  snprintf(
    m_MessageBuffer, sizeof(m_MessageBuffer), "Response %ld, Text: %s", m_HTTPCode, m_Output.c_str());
  return m_MessageBuffer;
}

template <typename ServerTraits>
const char *
RESTClient<ServerTraits>::GetUploadStatistics()
{
  return m_UploadMessageBuffer;
}

template <typename ServerTraits>
string
RESTClient<ServerTraits>::GetServerURL()
{
  return m_Traits.GetServerURL();
}

template <typename ServerTraits>
string
RESTClient<ServerTraits>::MakeFullURL(const std::string &rel_url)
{
  string base = m_Traits.GetServerURL();
  return base.empty() ? rel_url : base + "/" + rel_url;
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::SetRequestHeader(const char *name, const char *value)
{
  m_ExtraRequestHeaders[name] = value;
}

template <typename ServerTraits>
void
RESTClient<ServerTraits>::ClearRequestHeaders()
{
  m_ExtraRequestHeaders.clear();
}

template <typename ServerTraits>
std::string
RESTClient<ServerTraits>::GetResponseHeader(const char *name) const
{
  std::string key(name);
  std::transform(key.begin(), key.end(), key.begin(),
                 [](unsigned char c){ return std::tolower(c); });
  auto it = m_ResponseHeaders.find(key);
  return it != m_ResponseHeaders.end() ? it->second : "";
}

template <typename ServerTraits>
size_t
RESTClient<ServerTraits>::HeaderCallback(char *buffer, size_t size, size_t nitems, void *userdata)
{
  auto *headers = static_cast<std::map<std::string, std::string> *>(userdata);
  std::string line(buffer, size * nitems);

  // A status line starts a new response. When redirects are followed, CURL
  // passes the headers of every response, so keep only those of the last one
  if (line.compare(0, 5, "HTTP/") == 0)
    {
    headers->clear();
    return size * nitems;
    }

  auto colon = line.find(':');
  if (colon != std::string::npos)
    {
    std::string name  = line.substr(0, colon);
    std::string value = line.substr(colon + 1);

    auto trim = [](std::string &s) {
      auto f = s.find_first_not_of(" \t\r\n");
      auto l = s.find_last_not_of(" \t\r\n");
      s = (f == std::string::npos) ? "" : s.substr(f, l - f + 1);
    };
    trim(name);
    trim(value);
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c){ return std::tolower(c); });
    (*headers)[name] = value;
    }

  return size * nitems;
}

template <typename ServerTraits>
size_t
RESTClient<ServerTraits>::WriteCallback(void *contents, size_t size, size_t nmemb, void *userp)
{
  string *buffer = static_cast<string *>(userp);
  buffer->append((char *)contents, size * nmemb);
  return size * nmemb;
}

template <typename ServerTraits>
size_t
RESTClient<ServerTraits>::WriteToFileCallback(void *contents, size_t size, size_t nmemb, void *userp)
{
  FILE *file = static_cast<FILE *>(userp);
  return fwrite(contents, size, nmemb, file);
}


static void
REST_DebugDump(const char *text, FILE *stream, unsigned char *ptr, size_t size, char nohex)
{
  size_t i;
  size_t c;

  unsigned int width = 0x10;

  if (nohex)
    /* without the hex output, we can fit more on screen */
    width = 0x40;

  fprintf(stream, "%s, %10.10ld bytes (0x%8.8lx)\n", text, (long)size, (long)size);

  for (i = 0; i < size; i += width)
  {

    fprintf(stream, "%4.4lx: ", (long)i);

    if (!nohex)
    {
      /* hex not disabled, show it */
      for (c = 0; c < width; c++)
        if (i + c < size)
          fprintf(stream, "%02x ", ptr[i + c]);
        else
          fputs("   ", stream);
    }

    for (c = 0; (c < width) && (i + c < size); c++)
    {
      /* check for 0D0A; if found, skip past and start a new line of output */
      if (nohex && (i + c + 1 < size) && ptr[i + c] == 0x0D && ptr[i + c + 1] == 0x0A)
      {
        i += (c + 2 - width);
        break;
      }
      fprintf(stream, "%c", (ptr[i + c] >= 0x20) && (ptr[i + c] < 0x80) ? ptr[i + c] : '.');
      /* check again for 0D0A, to avoid an extra \n if it's at width */
      if (nohex && (i + c + 2 < size) && ptr[i + c + 1] == 0x0D && ptr[i + c + 2] == 0x0A)
      {
        i += (c + 3 - width);
        break;
      }
    }
    fputc('\n', stream); /* newline */
  }
  fflush(stream);
}


/**
 * Use this fuction to trace CURL communications:
 *
 *   // Trace on
 *   FILE *trace_file = fopen("/tmp/curl_trace.txt","wt");
 *   curl_easy_setopt(m_Curl, CURLOPT_DEBUGFUNCTION, &RESTClient::DebugCallback);
 *   curl_easy_setopt(m_Curl, CURLOPT_DEBUGDATA, trace_file);
 *   curl_easy_setopt(m_Curl, CURLOPT_VERBOSE, 1L);
 *   ...
 *   fclose(trace_file)
 */
int
REST_DebugCallback(void *handle, curl_infotype type, char *data, size_t size, void *userp)
{
  FILE       *trace_file = (FILE *)userp;
  const char *text;
  (void)handle; /* prevent compiler warning */

  switch (type)
  {
    case CURLINFO_TEXT:
      fprintf(trace_file, "== Info: %s", data);
    /* FALLTHROUGH */
    default: /* in case a new one is introduced to shock us */
      return 0;

    case CURLINFO_HEADER_OUT:
      text = "=> Send header";
      break;
    case CURLINFO_DATA_OUT:
      text = "=> Send data";
      break;
    case CURLINFO_SSL_DATA_OUT:
      text = "=> Send SSL data";
      break;
    case CURLINFO_HEADER_IN:
      text = "<= Recv header";
      break;
    case CURLINFO_DATA_IN:
      text = "<= Recv data";
      break;
    case CURLINFO_SSL_DATA_IN:
      text = "<= Recv SSL data";
      break;
  }

  REST_DebugDump(text, trace_file, (unsigned char *)data, size, true);
  return 0;
}

template class RESTClient<GenericServerTraits>;
template class RESTClient<DSSServerTraits>;
template class RESTClient<DLSServerTraits>;

template class RESTSharedData<GenericServerTraits>;
template class RESTSharedData<DSSServerTraits>;
template class RESTSharedData<DLSServerTraits>;

void
GenericServerTraits::SetupCookies(void *share, void *handle, const char *url, bool receive_cookie_mode)
{
  if (share)
  {
    if (receive_cookie_mode)
      curl_easy_setopt(handle, CURLOPT_COOKIEFILE, "");
    else
      curl_easy_setopt(handle, CURLOPT_COOKIEJAR, "");
  }
}

void
DSSServerTraits::SetServerURL(const char *baseurl)
{
  // Write server to file
  std::ofstream f_url(GetServerURLFile().c_str());
  f_url << baseurl;
  f_url.close();
}

void
DSSServerTraits::SetupCookies(void *share, void *handle, const char *url, bool receive_cookie_mode)
{
  // MD5 encode the server
  char hex_code[33];
  hex_code[32] = 0;
  itksysMD5 *md5 = itksysMD5_New();
  itksysMD5_Initialize(md5);
  itksysMD5_Append(md5, (unsigned char *) url, strlen(url));
  itksysMD5_FinalizeHex(md5, hex_code);
  itksysMD5_Delete(md5);

  string cookie_jar = GetDataDirectory() + "/cookie_" + hex_code + ".jar";
  if(receive_cookie_mode)
  {
    curl_easy_setopt(handle, CURLOPT_COOKIEFILE, nullptr);
    curl_easy_setopt(handle, CURLOPT_COOKIEJAR, cookie_jar.c_str());
  }
  else
  {
    curl_easy_setopt(handle, CURLOPT_COOKIEJAR, nullptr);
    curl_easy_setopt(handle, CURLOPT_COOKIEFILE, cookie_jar.c_str());
  }
}

string
DSSServerTraits::GetServerURLFile()
{
  std::string sfile = GetDataDirectory() + "/server";
  return SystemTools::ConvertToOutputPath(sfile);
}

string
DSSServerTraits::GetDataDirectory()
{
  // Compute the platform-independent home directory
  std::vector<std::string> split_path;
  SystemTools::SplitPath(DirectoryPrefix, split_path, true);
  std::string ddir = SystemTools::JoinPath(split_path);
  SystemTools::MakeDirectory(ddir.c_str());
  return ddir;
}

string
DSSServerTraits::GetServerURL()
{
  // If environment variable is set, then use it
  const char *server_env = SystemTools::GetEnv(ServerURLEnvironmentVariable);
  if (server_env)
    return server_env;

  std::string sfile = GetServerURLFile();
  if (!SystemTools::FileExists(sfile))
    throw IRISException("A server has not been configured yet - please sign in");
  try
  {
    std::string   url;
    std::ifstream ifs(sfile.c_str());
    ifs >> url;
    ifs.close();
    return url;
  }
  catch (std::exception &exc)
  {
    throw IRISException(
      "Failed to read server URL from %s, system exception: %s", sfile.c_str(), exc.what());
  }
}

void
DLSServerTraits::SetServerURL(const char *baseurl)
{
  m_ServerURL = baseurl;
}

void
DLSServerTraits::SetupCookies(void *share, void *handle, const char *url, bool receive_cookie_mode)
{
  if (share)
  {
    if (receive_cookie_mode)
      curl_easy_setopt(handle, CURLOPT_COOKIEFILE, "");
    else
      curl_easy_setopt(handle, CURLOPT_COOKIEJAR, "");
  }
}

string
DLSServerTraits::GetServerURL()
{
  return m_ServerURL;
}

bool
DSSRESTClient::Authenticate(const char *token)
{
  // Create and perform the request
  ostringstream o_url;
  o_url << MakeFullURL("api/login");
  curl_easy_setopt(m_Curl, CURLOPT_URL, o_url.str().c_str());

         // Data to post
  char post_buffer[1024];
  snprintf(post_buffer, sizeof(post_buffer), "token=%s", token);
  curl_easy_setopt(m_Curl, CURLOPT_POSTFIELDS, post_buffer);

         // Set up the cookie jar to receive cookies
  SetupCookies(true);

         // Capture output
  m_Output.clear();
  curl_easy_setopt(m_Curl, CURLOPT_WRITEFUNCTION, RESTClient::WriteCallback);
  curl_easy_setopt(m_Curl, CURLOPT_WRITEDATA, &m_Output);

         // Make request
  CURLcode res = curl_easy_perform(m_Curl);

  if (res != CURLE_OK)
    throw IRISException("CURL library error: %s\n%s", curl_easy_strerror(res), m_ErrorBuffer);

         // Return success or failure
  string success_pattern = "logged in as ";
  return m_Output.compare(0, success_pattern.length(), success_pattern) == 0;
}

