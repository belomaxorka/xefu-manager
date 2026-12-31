/* Host only. Stub HTTP transport so no request can leave the test process. */
#include <stdarg.h>
#include "../src/update.c"

static char last_url[1024];
static Buffer *target;
int downloads;

CURLcode __wrap_curl_easy_setopt(CURL *curl, CURLoption option, ...)
{
    (void)curl;
    va_list args;
    va_start(args, option);
    if (option == CURLOPT_URL)
        snprintf(last_url, sizeof(last_url), "%s", va_arg(args, const char *));
    if (option == CURLOPT_WRITEDATA)
        target = va_arg(args, Buffer *);
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *curl)
{
    (void)curl;
    const char *source;
    if (strstr(last_url, API "commits?"))
        source = "head.json";
    else if (strstr(last_url, API "git/trees/"))
        source = "tree.json";
    else if (strstr(last_url, RAW)) {
        source = strrchr(last_url, '/') + 1;
        downloads++;
    } else
        return CURLE_URL_MALFORMAT;
    FILE *f = fopen(source, "rb");
    if (!f)
        return CURLE_COULDNT_CONNECT;
    char tmp[137];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f))) {
        if (receive(tmp, 1, n, target) != n) {
            fclose(f);
            return CURLE_WRITE_ERROR;
        }
    }
    fclose(f);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *curl, CURLINFO info, ...)
{
    (void)curl;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = 200;
    va_end(args);
    return CURLE_OK;
}
