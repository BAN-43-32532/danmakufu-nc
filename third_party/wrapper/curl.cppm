module;
#include <curl/curl.h>
export module dnc.vendor.curl;

// Isolate libc declarations from the standard library module, including glibc pthread types.
export {
  using ::CURL;
  using ::curl_blob;
  using ::curl_easy_cleanup;
  using ::curl_easy_getinfo;
  using ::curl_easy_init;
  using ::curl_easy_setopt;
  using ::curl_global_cleanup;
  using ::curl_global_init;
  using ::curl_multi_add_handle;
  using ::curl_multi_cleanup;
  using ::curl_multi_info_read;
  using ::curl_multi_init;
  using ::curl_multi_perform;
  using ::curl_multi_poll;
  using ::curl_multi_remove_handle;
  using ::curl_multi_wakeup;
  using ::curl_off_t;
  using ::CURLE_OK;
  using ::CURLINFO_CONTENT_LENGTH_DOWNLOAD_T;
  using ::CURLINFO_EFFECTIVE_URL;
  using ::CURLINFO_REDIRECT_URL;
  using ::CURLINFO_RESPONSE_CODE;
  using ::CURLM;
  using ::CURLM_OK;
  using ::CURLMSG_DONE;
  using ::CURLOPT_CAINFO_BLOB;
  using ::CURLOPT_CONNECTTIMEOUT;
  using ::CURLOPT_FOLLOWLOCATION;
  using ::CURLOPT_MAXFILESIZE_LARGE;
  using ::CURLOPT_MAXREDIRS;
  using ::CURLOPT_NOBODY;
  using ::CURLOPT_NOPROGRESS;
  using ::CURLOPT_NOPROXY;
  using ::CURLOPT_NOSIGNAL;
  using ::CURLOPT_PROTOCOLS_STR;
  using ::CURLOPT_RANGE;
  using ::CURLOPT_REDIR_PROTOCOLS_STR;
  using ::CURLOPT_SSL_VERIFYHOST;
  using ::CURLOPT_SSL_VERIFYPEER;
  using ::CURLOPT_SSLVERSION;
  using ::CURLOPT_TIMEOUT;
  using ::CURLOPT_URL;
  using ::CURLOPT_USERAGENT;
  using ::CURLOPT_WRITEDATA;
  using ::CURLOPT_WRITEFUNCTION;
  using ::CURLOPT_XFERINFODATA;
  using ::CURLOPT_XFERINFOFUNCTION;
  using ::CURLoption;
  inline constexpr auto curl_blob_copy      = CURL_BLOB_COPY;
  inline constexpr auto curl_global_default = CURL_GLOBAL_DEFAULT;
  inline constexpr auto curl_tls_12         = CURL_SSLVERSION_TLSv1_2;
}
